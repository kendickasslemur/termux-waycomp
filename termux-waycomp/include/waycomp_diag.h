#ifndef WAYCOMP_DIAG_H
#define WAYCOMP_DIAG_H

#include <pthread.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum waycomp_render_backend {
    WAYCOMP_BACKEND_UNINITIALIZED = 0,
    WAYCOMP_BACKEND_AHB_DIRECT    = 1, /* 0 CPU copy, 0 GPU copy */
    WAYCOMP_BACKEND_DMABUF_VK_AHB = 2, /* 0 CPU copy, 1 GPU blit to AHB */
    WAYCOMP_BACKEND_SHM_VK_STAGE  = 3, /* 0/1 CPU copy, 1 GPU upload (explicit fallback) */
    WAYCOMP_BACKEND_SW_EXPLICIT   = 4  /* Only if WAYCOMP_ALLOW_SW_RENDER=1 */
} waycomp_render_backend_t;

typedef struct waycomp_diag_counters {
    pthread_mutex_t lock;
    uint64_t total_frames;
    uint64_t dropped_frames;
    uint64_t cpu_copies_last_frame;
    uint64_t gpu_copies_last_frame;
    uint64_t total_cpu_copies;
    uint64_t total_gpu_copies;
    uint64_t dmabuf_import_failures;
    uint64_t ahb_alloc_failures;
    uint64_t frame_time_us_last;
    uint64_t frame_time_us_ema;
    uint64_t presentation_latency_us_last;
    uint64_t presentation_latency_us_ema;
    uint64_t resident_buffer_bytes;
    int32_t last_error_code;
    waycomp_render_backend_t active_backend;
    char active_gpu[96];
} waycomp_diag_counters_t;

void waycomp_diag_init(waycomp_diag_counters_t *diag,
                       waycomp_render_backend_t backend,
                       const char *gpu_name);

void waycomp_diag_destroy(waycomp_diag_counters_t *diag);

void waycomp_diag_record_frame(waycomp_diag_counters_t *diag,
                               uint64_t cpu_copies,
                               uint64_t gpu_copies,
                               uint64_t frame_time_us,
                               uint64_t present_latency_us,
                               int dropped);

void waycomp_diag_record_import_failure(waycomp_diag_counters_t *diag, int err_code);
void waycomp_diag_set_resident_bytes(waycomp_diag_counters_t *diag, uint64_t bytes);
void waycomp_diag_set_backend(waycomp_diag_counters_t *diag,
                              waycomp_render_backend_t backend,
                              const char *gpu_name);
uint64_t waycomp_diag_next_frame_seq(waycomp_diag_counters_t *diag);
const char *waycomp_backend_name(waycomp_render_backend_t backend);
int waycomp_diag_format_json(waycomp_diag_counters_t *diag, char *buf, size_t buf_sz);

#ifdef __cplusplus
}
#endif

#endif /* WAYCOMP_DIAG_H */
