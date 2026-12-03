#define _GNU_SOURCE
#include "waycomp_damage.h"
#include "waycomp_diag.h"
#include "waycomp_dmabuf.h"
#include "waycomp_drm_virt.h"
#include "waycomp_ipc.h"
#include "waycomp_vk_bridge.h"
#include "waycomp_wl.h"

#include <assert.h>
#include <errno.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <unistd.h>

static void test_ipc_roundtrip_with_scm_rights(void) {
    int sv[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);

    int pipe_fds[2];
    assert(pipe(pipe_fds) == 0);
    const char *secret = "sync_fence_payload";
    assert(write(pipe_fds[1], secret, strlen(secret)) == (ssize_t)strlen(secret));

    waycomp_msg_frame_commit_t tx = {
        .buffer_id = 42,
        .frame_seq = 1001,
        .commit_time_ns = 987654321ULL,
        .has_acquire_fence = 1,
        .damage_count = 1,
    };
    tx.damage[0] = (waycomp_rect_t){ 10, 20, 400, 300 };

    waycomp_ipc_header_t hdr = {
        .magic = WAYCOMP_IPC_MAGIC,
        .version = WAYCOMP_IPC_VERSION,
        .type = WAYCOMP_MSG_FRAME_COMMIT,
        .payload_size = (uint32_t)sizeof(tx),
        .fd_count = 1,
        .seq = 77
    };

    assert(waycomp_ipc_send_msg(sv[0], &hdr, &tx, &pipe_fds[0], 1) == 0);

    waycomp_ipc_header_t rx_hdr;
    waycomp_msg_frame_commit_t rx;
    int rx_fds[WAYCOMP_MAX_FDS_PER_MSG];
    size_t rx_fd_count = 0;

    assert(waycomp_ipc_recv_msg(sv[1], &rx_hdr, &rx, sizeof(rx),
                                rx_fds, WAYCOMP_MAX_FDS_PER_MSG, &rx_fd_count) == 0);
    assert(rx_hdr.magic == WAYCOMP_IPC_MAGIC);
    assert(rx_hdr.type == WAYCOMP_MSG_FRAME_COMMIT);
    assert(rx_hdr.seq == 77);
    assert(rx_fd_count == 1);
    assert(rx.buffer_id == 42);
    assert(rx.damage[0].width == 400);

    char buf[32] = {0};
    assert(read(rx_fds[0], buf, sizeof(buf) - 1) == (ssize_t)strlen(secret));
    assert(strcmp(buf, secret) == 0);

    close(rx_fds[0]);
    close(pipe_fds[0]);
    close(pipe_fds[1]);
    close(sv[0]);
    close(sv[1]);
}

static void test_ipc_rejects_bad_magic_and_truncation(void) {
    waycomp_ipc_header_t bad = {
        .magic = 0xDEADBEEFu,
        .version = WAYCOMP_IPC_VERSION,
        .type = WAYCOMP_MSG_HELLO,
        .payload_size = 0,
        .fd_count = 0,
        .seq = 1
    };
    assert(waycomp_ipc_validate_header(&bad) == -EPROTO);

    int sv[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
    waycomp_ipc_header_t ok = {
        .magic = WAYCOMP_IPC_MAGIC,
        .version = WAYCOMP_IPC_VERSION,
        .type = WAYCOMP_MSG_HELLO,
        .payload_size = 0,
        .fd_count = 0,
        .seq = 2
    };
    int dummy = 0;
    /* Attempt 64-bit fd_count truncation bypass: (1ULL << 32) + 1 */
    size_t huge_fd_count = ((size_t)1 << 32) + 1;
    if (sizeof(size_t) > 4) {
        assert(waycomp_ipc_send_msg(sv[0], &ok, NULL, &dummy, huge_fd_count) == -EMSGSIZE);
    }
    close(sv[0]);
    close(sv[1]);
}

static void test_damage_coalescing_and_overflow(void) {
    waycomp_damage_ring_t ring;
    waycomp_damage_init(&ring, 1080, 2340);
    waycomp_damage_reset(&ring);

    for (int i = 0; i < 18; i++) {
        waycomp_damage_add(&ring, i * 10, i * 20, 15, 25);
    }

    waycomp_rect_t out[WAYCOMP_MAX_DAMAGE_RECTS];
    uint32_t count = waycomp_damage_export(&ring, out, WAYCOMP_MAX_DAMAGE_RECTS);
    assert(count == 1);
    assert(out[0].x == 0);
    assert(out[0].y == 0);
    assert(out[0].width == 17 * 10 + 15);
    assert(out[0].height == 17 * 20 + 25);

    /* Integer overflow regression check under UBSan */
    waycomp_damage_reset(&ring);
    waycomp_damage_add(&ring, INT32_MAX - 10, 0, 500, 500);
    waycomp_damage_add(&ring, -50, -50, INT32_MAX, 100);
    count = waycomp_damage_export(&ring, out, WAYCOMP_MAX_DAMAGE_RECTS);
    assert(count == 1);
    assert(out[0].x == 0);
    assert(out[0].y == 0);
    assert(out[0].width == 1080);
    assert(out[0].height == 50);
}

static void test_dmabuf_validator_bounds_and_overflow(void) {
    waycomp_drm_caps_t caps;
    waycomp_drm_probe_caps(&caps);

    int fds[2];
    assert(pipe(fds) == 0);

    waycomp_dmabuf_params_t p = {
        .width = 1080,
        .height = 2340,
        .drm_fourcc = WAYCOMP_DRM_FORMAT_ARGB8888,
        .num_planes = 1,
    };
    p.planes[0] = (waycomp_dmabuf_plane_t){
        .fd = fds[0],
        .offset = 0,
        .stride = 1080 * 4,
        .modifier = WAYCOMP_DRM_FORMAT_MOD_LINEAR
    };
    assert(waycomp_dmabuf_validate_params(&caps, &p) == 0);

    /* Stride * height overflow */
    p.planes[0].stride = 0xFFFFFFFFu;
    p.height = 100;
    assert(waycomp_dmabuf_validate_params(&caps, &p) == -EOVERFLOW);

    /* Undersized stride */
    p.height = 100;
    p.planes[0].stride = 100;
    assert(waycomp_dmabuf_validate_params(&caps, &p) == -EINVAL);

    /* Unsupported format */
    p.planes[0].stride = 1080 * 4;
    p.drm_fourcc = WAYCOMP_FOURCC('N', 'O', 'P', 'E');
    assert(waycomp_dmabuf_validate_params(&caps, &p) == -ENOTSUP);

    close(fds[0]);
    close(fds[1]);
}

static void test_honest_drm_caps(void) {
    waycomp_drm_caps_t caps;
    waycomp_drm_probe_caps(&caps);
    assert(caps.drm_kms_master_available == false);
    assert(waycomp_drm_is_format_supported(&caps, WAYCOMP_DRM_FORMAT_ARGB8888, WAYCOMP_DRM_FORMAT_MOD_LINEAR));
    assert(!waycomp_drm_is_format_supported(&caps, WAYCOMP_FOURCC('B', 'A', 'D', '0'), WAYCOMP_DRM_FORMAT_MOD_LINEAR));
}

static void test_surface_double_buffer_and_fds(void) {
    waycomp_wl_surface_t surf;
    waycomp_surface_init(&surf, 1, 1080, 2340);

    int p1[2], p2[2], f1[2];
    assert(pipe(p1) == 0);
    assert(pipe(p2) == 0);
    assert(pipe(f1) == 0);

    waycomp_surface_attach_pending(&surf, true, p1[0], 1080, 2340, 4320,
                                   WAYCOMP_DRM_FORMAT_ARGB8888, WAYCOMP_DRM_FORMAT_MOD_LINEAR);
    waycomp_surface_set_acquire_fence(&surf, f1[0]);
    /* Replacing pending buffer before commit must close p1[0] cleanly */
    waycomp_surface_attach_pending(&surf, true, p2[0], 1080, 2340, 4320,
                                   WAYCOMP_DRM_FORMAT_ARGB8888, WAYCOMP_DRM_FORMAT_MOD_LINEAR);
    waycomp_surface_commit(&surf);
    assert(surf.commit_seq == 1);
    assert(surf.current.buffer_fd == p2[0]);
    assert(surf.pending.buffer_fd == -1);
    assert(waycomp_surface_ack_configure(&surf, 1) == 0);
    assert(waycomp_surface_ack_configure(&surf, 999) == -EINVAL);

    waycomp_surface_destroy(&surf);
    close(p1[1]);
    close(p2[1]);
    close(f1[1]);
}

typedef struct race_ctx {
    waycomp_diag_counters_t *diag;
    waycomp_ahb_pool_t *pool;
} race_ctx_t;

static void test_ahb_pool_exhaustion_and_overflow(void) {
    waycomp_diag_counters_t diag;
    waycomp_diag_init(&diag, WAYCOMP_BACKEND_UNINITIALIZED, "probe");
    waycomp_diag_set_backend(&diag, WAYCOMP_BACKEND_DMABUF_VK_AHB, "Turnip \"Adreno\" 640");

    waycomp_ahb_pool_t pool;
    waycomp_ahb_pool_init(&pool, &diag);

    uint64_t ids[WAYCOMP_AHB_POOL_CAP];
    for (int i = 0; i < WAYCOMP_AHB_POOL_CAP; i++) {
        int slot = waycomp_ahb_pool_acquire(&pool, 1080, 2340, WAYCOMP_DRM_FORMAT_ARGB8888, &ids[i]);
        assert(slot >= 0);
    }

    /* All WAYCOMP_AHB_POOL_CAP slots in flight -> must fail cleanly with -EBUSY */
    uint64_t extra_id = 0;
    assert(waycomp_ahb_pool_acquire(&pool, 1080, 2340, WAYCOMP_DRM_FORMAT_ARGB8888, &extra_id) == -EBUSY);

    /* Release slot 0 and reacquire -> reuses cached buffer_id */
    assert(waycomp_ahb_pool_release(&pool, ids[0], -1) == 0);
    uint64_t reused_id = 0;
    assert(waycomp_ahb_pool_acquire(&pool, 1080, 2340, WAYCOMP_DRM_FORMAT_ARGB8888, &reused_id) >= 0);
    assert(reused_id == ids[0]);

    /* 64-bit byte size overflow check */
    assert(waycomp_ahb_pool_acquire(&pool, UINT32_MAX, UINT32_MAX, WAYCOMP_DRM_FORMAT_ARGB8888, &extra_id) == -EOVERFLOW);

    waycomp_ahb_pool_destroy(&pool);
    waycomp_diag_destroy(&diag);
}

static void *worker_frames_and_pool(void *arg) {
    race_ctx_t *ctx = (race_ctx_t *)arg;
    for (int i = 0; i < 200; i++) {
        uint64_t buf_id = 0;
        (void)waycomp_diag_next_frame_seq(ctx->diag);
        int slot = waycomp_ahb_pool_acquire(
            ctx->pool, 1080, 2340, WAYCOMP_DRM_FORMAT_ARGB8888, &buf_id);
        waycomp_diag_record_frame(ctx->diag, 0, 1, 16667, 4100, 0);
        if (slot >= 0) {
            waycomp_ahb_pool_release(ctx->pool, buf_id, -1);
        }
    }
    return NULL;
}

static void *worker_json_reader(void *arg) {
    race_ctx_t *ctx = (race_ctx_t *)arg;
    char buf[1024];
    for (int i = 0; i < 200; i++) {
        int n = waycomp_diag_format_json(ctx->diag, buf, sizeof(buf));
        assert(n > 0);
    }
    return NULL;
}

static void test_multithreaded_diag_and_pool_tsan(void) {
    waycomp_diag_counters_t diag;
    waycomp_diag_init(&diag, WAYCOMP_BACKEND_DMABUF_VK_AHB, "Turnip \"Adreno\" 640");
    waycomp_ahb_pool_t pool;
    waycomp_ahb_pool_init(&pool, &diag);

    race_ctx_t ctx = { .diag = &diag, .pool = &pool };
    pthread_t t1, t2, t3;
    assert(pthread_create(&t1, NULL, worker_frames_and_pool, &ctx) == 0);
    assert(pthread_create(&t2, NULL, worker_frames_and_pool, &ctx) == 0);
    assert(pthread_create(&t3, NULL, worker_json_reader, &ctx) == 0);
    pthread_join(t1, NULL);
    pthread_join(t2, NULL);
    pthread_join(t3, NULL);

    assert(diag.total_frames == 400);
    assert(diag.total_cpu_copies == 0);
    assert(diag.total_gpu_copies == 400);

    char json[1024];
    assert(waycomp_diag_format_json(&diag, json, sizeof(json)) > 0);
    assert(strstr(json, "Turnip \\\"Adreno\\\" 640") != NULL);

    waycomp_ahb_pool_destroy(&pool);
    waycomp_diag_destroy(&diag);
}

static void test_vk_bridge_submit_and_release(void) {
    setenv("WAYCOMP_ALLOW_SW_RENDER", "1", 1);

    waycomp_diag_counters_t diag;
    waycomp_diag_init(&diag, WAYCOMP_BACKEND_UNINITIALIZED, "init");

    int sv[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);

    waycomp_vk_bridge_t bridge;
    assert(waycomp_vk_bridge_init(&bridge, sv[0], &diag) == 0);

    int dmabuf_pipe[2];
    int fence_pipe[2];
    assert(pipe(dmabuf_pipe) == 0);
    assert(pipe(fence_pipe) == 0);

    waycomp_dmabuf_params_t p = {
        .width = 1080,
        .height = 2340,
        .drm_fourcc = WAYCOMP_DRM_FORMAT_ARGB8888,
        .num_planes = 1,
    };
    p.planes[0] = (waycomp_dmabuf_plane_t){
        .fd = dmabuf_pipe[0],
        .offset = 0,
        .stride = 1080 * 4,
        .modifier = WAYCOMP_DRM_FORMAT_MOD_LINEAR
    };

    waycomp_damage_ring_t damage;
    waycomp_damage_init(&damage, 1080, 2340);
    waycomp_damage_reset(&damage);
    waycomp_damage_add(&damage, 10, 20, 200, 300);

    assert(waycomp_vk_bridge_submit_dmabuf(&bridge, &p, fence_pipe[0], &damage) == 0);

    waycomp_ipc_header_t rx_hdr;
    waycomp_msg_frame_commit_t rx_commit;
    int rx_fds[WAYCOMP_MAX_FDS_PER_MSG];
    size_t rx_fd_count = 0;
    assert(waycomp_ipc_recv_msg(sv[1], &rx_hdr, &rx_commit, sizeof(rx_commit),
                                rx_fds, WAYCOMP_MAX_FDS_PER_MSG, &rx_fd_count) == 0);
    assert(rx_hdr.type == WAYCOMP_MSG_FRAME_COMMIT);
    assert(rx_fd_count == 1);
    assert(rx_commit.buffer_id != 0);
    assert(rx_commit.damage_count == 1);
    assert(rx_commit.damage[0].width == 200);
    close(rx_fds[0]);

    assert(waycomp_vk_bridge_release_buffer(&bridge, rx_commit.buffer_id, -1) == 0);

    waycomp_vk_bridge_destroy(&bridge);
    waycomp_diag_destroy(&diag);
    close(dmabuf_pipe[0]);
    close(dmabuf_pipe[1]);
    close(fence_pipe[1]);
    close(sv[0]);
    close(sv[1]);
}

static void *worker_vk_submit(void *arg) {
    waycomp_vk_bridge_t *bridge = (waycomp_vk_bridge_t *)arg;
    int pfd[2];
    assert(pipe(pfd) == 0);
    waycomp_dmabuf_params_t p = {
        .width = 640,
        .height = 480,
        .drm_fourcc = WAYCOMP_DRM_FORMAT_ARGB8888,
        .num_planes = 1,
    };
    p.planes[0] = (waycomp_dmabuf_plane_t){
        .fd = pfd[0],
        .offset = 0,
        .stride = 640 * 4,
        .modifier = WAYCOMP_DRM_FORMAT_MOD_LINEAR
    };
    for (int i = 0; i < 60; i++) {
        (void)waycomp_vk_bridge_submit_dmabuf(bridge, &p, -1, NULL);
        (void)waycomp_vk_bridge_release_buffer(bridge, (uint64_t)((i % WAYCOMP_AHB_POOL_CAP) + 1), -1);
    }
    close(pfd[0]);
    close(pfd[1]);
    return NULL;
}

static void test_vk_bridge_multithreaded_tsan(void) {
    setenv("WAYCOMP_ALLOW_SW_RENDER", "1", 1);
    waycomp_diag_counters_t diag;
    waycomp_diag_init(&diag, WAYCOMP_BACKEND_UNINITIALIZED, "init");

    waycomp_vk_bridge_t bridge;
    assert(waycomp_vk_bridge_init(&bridge, -1, &diag) == 0);

    pthread_t t1, t2;
    assert(pthread_create(&t1, NULL, worker_vk_submit, &bridge) == 0);
    assert(pthread_create(&t2, NULL, worker_vk_submit, &bridge) == 0);
    pthread_join(t1, NULL);
    pthread_join(t2, NULL);

    waycomp_vk_bridge_destroy(&bridge);
    waycomp_diag_destroy(&diag);
}

static void test_vk_bridge_submit_shm(void) {
    setenv("WAYCOMP_ALLOW_SW_RENDER", "1", 1);

    waycomp_diag_counters_t diag;
    waycomp_diag_init(&diag, WAYCOMP_BACKEND_UNINITIALIZED, "init");

    int sv[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);

    waycomp_vk_bridge_t bridge;
    assert(waycomp_vk_bridge_init(&bridge, sv[0], &diag) == 0);

    uint32_t pixels[64 * 64];
    memset(pixels, 0x7F, sizeof(pixels));

    waycomp_damage_ring_t damage;
    waycomp_damage_init(&damage, 64, 64);
    waycomp_damage_reset(&damage);
    waycomp_damage_add(&damage, 0, 0, 32, 32);

    assert(waycomp_vk_bridge_submit_shm(
        &bridge, pixels, 64, 64, 64 * 4, WAYCOMP_DRM_FORMAT_ARGB8888, &damage) == 0);

    waycomp_ipc_header_t rx_hdr;
    waycomp_msg_frame_commit_t rx_commit;
    int rx_fds[WAYCOMP_MAX_FDS_PER_MSG];
    size_t rx_fd_count = 0;
    assert(waycomp_ipc_recv_msg(sv[1], &rx_hdr, &rx_commit, sizeof(rx_commit),
                                rx_fds, WAYCOMP_MAX_FDS_PER_MSG, &rx_fd_count) == 0);
    assert(rx_hdr.type == WAYCOMP_MSG_FRAME_COMMIT);
    assert(rx_commit.buffer_id != 0);
    assert(rx_commit.damage_count == 1);
    assert(rx_commit.damage[0].width == 32);
    for (size_t i = 0; i < rx_fd_count; i++) close(rx_fds[i]);

    assert(diag.total_frames == 1);
    assert(diag.total_cpu_copies == 1);
    assert(diag.total_gpu_copies == 0);

    assert(waycomp_vk_bridge_release_buffer(&bridge, rx_commit.buffer_id, -1) == 0);

    /* Reject undersized stride cleanly */
    assert(waycomp_vk_bridge_submit_shm(
        &bridge, pixels, 64, 64, 32, WAYCOMP_DRM_FORMAT_ARGB8888, NULL) == -EINVAL);

    waycomp_vk_bridge_destroy(&bridge);
    waycomp_diag_destroy(&diag);
    close(sv[0]);
    close(sv[1]);
}

int main(void) {
    test_ipc_roundtrip_with_scm_rights();
    test_ipc_rejects_bad_magic_and_truncation();
    test_damage_coalescing_and_overflow();
    test_dmabuf_validator_bounds_and_overflow();
    test_honest_drm_caps();
    test_surface_double_buffer_and_fds();
    test_ahb_pool_exhaustion_and_overflow();
    test_multithreaded_diag_and_pool_tsan();
    test_vk_bridge_submit_and_release();
    test_vk_bridge_multithreaded_tsan();
    test_vk_bridge_submit_shm();
    printf("All termux-waycomp C11 core & concurrency tests passed.\n");
    return 0;
}
