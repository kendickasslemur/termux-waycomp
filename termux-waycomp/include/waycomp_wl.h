#ifndef WAYCOMP_WL_H
#define WAYCOMP_WL_H

#include "waycomp_damage.h"
#include "waycomp_diag.h"
#include "waycomp_ipc.h"

#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define WAYCOMP_AHB_POOL_CAP 4

typedef struct waycomp_ahb_pool_slot {
    uint64_t buffer_id;
    uint32_t width;
    uint32_t height;
    uint32_t drm_fourcc;
    uint64_t byte_size;
    bool allocated;
    bool in_flight_surfaceflinger;
    bool sent_to_android;
    int release_fence_fd;
    void *native_handle; /* AHardwareBuffer* on Android, NULL on non-Android */
} waycomp_ahb_pool_slot_t;

typedef struct waycomp_ahb_pool {
    pthread_mutex_t lock;
    waycomp_ahb_pool_slot_t slots[WAYCOMP_AHB_POOL_CAP];
    uint64_t next_id;
    uint32_t cursor;
    waycomp_diag_counters_t *diag;
} waycomp_ahb_pool_t;

typedef struct waycomp_wl_surface_state {
    bool has_buffer;
    bool is_dmabuf;
    int buffer_fd;
    int acquire_fence_fd;
    uint32_t width;
    uint32_t height;
    uint32_t stride;
    uint32_t drm_fourcc;
    uint64_t modifier;
    int32_t buffer_scale;
    uint32_t transform;
    waycomp_damage_ring_t damage;
} waycomp_wl_surface_state_t;

typedef struct waycomp_wl_surface {
    pthread_mutex_t lock;
    uint32_t id;
    uint64_t commit_seq;
    waycomp_wl_surface_state_t pending;
    waycomp_wl_surface_state_t current;
    uint32_t last_configure_serial;
    uint32_t acked_configure_serial;
    bool xdg_configured;
    bool decoration_ssd;
} waycomp_wl_surface_t;

void waycomp_ahb_pool_init(waycomp_ahb_pool_t *pool, waycomp_diag_counters_t *diag);
void waycomp_ahb_pool_destroy(waycomp_ahb_pool_t *pool);

/* Acquires a non-in-flight slot for (width, height, fourcc), returning slot index or -EBUSY/-EINVAL. */
int waycomp_ahb_pool_acquire(waycomp_ahb_pool_t *pool,
                             uint32_t width,
                             uint32_t height,
                             uint32_t drm_fourcc,
                             uint64_t *out_buffer_id);

void waycomp_ahb_pool_reset_registrations(waycomp_ahb_pool_t *pool);
bool waycomp_ahb_pool_is_sent(waycomp_ahb_pool_t *pool, int slot_idx, uint64_t buffer_id);
void waycomp_ahb_pool_mark_sent(waycomp_ahb_pool_t *pool, int slot_idx, uint64_t buffer_id, bool sent);

/* Marks a buffer_id as released by SurfaceFlinger with optional release_fence_fd (ownership transferred). */
int waycomp_ahb_pool_release(waycomp_ahb_pool_t *pool, uint64_t buffer_id, int release_fence_fd);

void waycomp_surface_init(waycomp_wl_surface_t *surf, uint32_t id, uint32_t width, uint32_t height);
void waycomp_surface_destroy(waycomp_wl_surface_t *surf);
void waycomp_surface_attach_pending(waycomp_wl_surface_t *surf,
                                    bool is_dmabuf,
                                    int fd,
                                    uint32_t width,
                                    uint32_t height,
                                    uint32_t stride,
                                    uint32_t fourcc,
                                    uint64_t modifier);
void waycomp_surface_set_acquire_fence(waycomp_wl_surface_t *surf, int fence_fd);
void waycomp_surface_commit(waycomp_wl_surface_t *surf);
int waycomp_surface_ack_configure(waycomp_wl_surface_t *surf, uint32_t serial);

#ifdef __cplusplus
}
#endif

#endif /* WAYCOMP_WL_H */
