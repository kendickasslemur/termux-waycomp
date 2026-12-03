#include "waycomp_wl.h"

#include <errno.h>
#include <limits.h>
#include <string.h>
#include <unistd.h>

static void close_fd_safe(int *fd) {
    if (fd && *fd >= 0) {
        close(*fd);
        *fd = -1;
    }
}

void waycomp_ahb_pool_init(waycomp_ahb_pool_t *pool, waycomp_diag_counters_t *diag) {
    if (!pool) return;
    memset(pool, 0, sizeof(*pool));
    pthread_mutex_init(&pool->lock, NULL);
    for (int i = 0; i < WAYCOMP_AHB_POOL_CAP; i++) {
        pool->slots[i].release_fence_fd = -1;
    }
    pool->next_id = 1;
    pool->diag = diag;
}

void waycomp_ahb_pool_destroy(waycomp_ahb_pool_t *pool) {
    if (!pool) return;
    pthread_mutex_lock(&pool->lock);
    for (int i = 0; i < WAYCOMP_AHB_POOL_CAP; i++) {
        close_fd_safe(&pool->slots[i].release_fence_fd);
        pool->slots[i].allocated = false;
        pool->slots[i].in_flight_surfaceflinger = false;
        pool->slots[i].sent_to_android = false;
        pool->slots[i].byte_size = 0;
    }
    if (pool->diag) {
        waycomp_diag_set_resident_bytes(pool->diag, 0);
    }
    pthread_mutex_unlock(&pool->lock);
    pthread_mutex_destroy(&pool->lock);
}

int waycomp_ahb_pool_acquire(waycomp_ahb_pool_t *pool,
                             uint32_t width,
                             uint32_t height,
                             uint32_t drm_fourcc,
                             uint64_t *out_buffer_id) {
    if (!pool || !out_buffer_id || width == 0 || height == 0) return -EINVAL;

    /* Overflow-safe 4-bpp buffer size calculation */
    uint64_t bpp = 4ULL;
    uint64_t row_bytes = 0;
    uint64_t total_bytes = 0;
    if (__builtin_mul_overflow((uint64_t)width, bpp, &row_bytes) ||
        __builtin_mul_overflow(row_bytes, (uint64_t)height, &total_bytes)) {
        return -EOVERFLOW;
    }

    pthread_mutex_lock(&pool->lock);

    int chosen = -1;
    /* First prefer an already-allocated, idle slot matching exact geometry & format */
    for (int k = 0; k < WAYCOMP_AHB_POOL_CAP; k++) {
        int idx = (int)((pool->cursor + (uint32_t)k) % WAYCOMP_AHB_POOL_CAP);
        waycomp_ahb_pool_slot_t *s = &pool->slots[idx];
        if (!s->in_flight_surfaceflinger && s->allocated &&
            s->width == width && s->height == height && s->drm_fourcc == drm_fourcc) {
            chosen = idx;
            break;
        }
    }

    /* Otherwise pick any non-in-flight slot and reallocate metadata */
    if (chosen < 0) {
        for (int k = 0; k < WAYCOMP_AHB_POOL_CAP; k++) {
            int idx = (int)((pool->cursor + (uint32_t)k) % WAYCOMP_AHB_POOL_CAP);
            if (!pool->slots[idx].in_flight_surfaceflinger) {
                chosen = idx;
                break;
            }
        }
    }

    if (chosen < 0) {
        pthread_mutex_unlock(&pool->lock);
        return -EBUSY;
    }

    waycomp_ahb_pool_slot_t *slot = &pool->slots[chosen];
    if (!slot->allocated || slot->width != width ||
        slot->height != height || slot->drm_fourcc != drm_fourcc) {
        slot->buffer_id = pool->next_id++;
        slot->width = width;
        slot->height = height;
        slot->drm_fourcc = drm_fourcc;
        slot->byte_size = total_bytes;
        slot->allocated = true;
        slot->sent_to_android = false;
    }

    close_fd_safe(&slot->release_fence_fd);
    slot->in_flight_surfaceflinger = true;
    pool->cursor = (uint32_t)((chosen + 1) % WAYCOMP_AHB_POOL_CAP);
    *out_buffer_id = slot->buffer_id;

    if (pool->diag) {
        uint64_t sum = 0;
        for (int i = 0; i < WAYCOMP_AHB_POOL_CAP; i++) {
            if (pool->slots[i].allocated) sum += pool->slots[i].byte_size;
        }
        waycomp_diag_set_resident_bytes(pool->diag, sum);
    }

    pthread_mutex_unlock(&pool->lock);
    return chosen;
}

void waycomp_ahb_pool_reset_registrations(waycomp_ahb_pool_t *pool) {
    if (!pool) return;
    pthread_mutex_lock(&pool->lock);
    for (int i = 0; i < WAYCOMP_AHB_POOL_CAP; i++) {
        pool->slots[i].sent_to_android = false;
    }
    pthread_mutex_unlock(&pool->lock);
}

bool waycomp_ahb_pool_is_sent(waycomp_ahb_pool_t *pool, int slot_idx, uint64_t buffer_id) {
    if (!pool || slot_idx < 0 || slot_idx >= WAYCOMP_AHB_POOL_CAP) return false;
    pthread_mutex_lock(&pool->lock);
    bool sent = pool->slots[slot_idx].allocated &&
                pool->slots[slot_idx].buffer_id == buffer_id &&
                pool->slots[slot_idx].sent_to_android;
    pthread_mutex_unlock(&pool->lock);
    return sent;
}

void waycomp_ahb_pool_mark_sent(waycomp_ahb_pool_t *pool, int slot_idx, uint64_t buffer_id, bool sent) {
    if (!pool || slot_idx < 0 || slot_idx >= WAYCOMP_AHB_POOL_CAP) return;
    pthread_mutex_lock(&pool->lock);
    if (pool->slots[slot_idx].allocated && pool->slots[slot_idx].buffer_id == buffer_id) {
        pool->slots[slot_idx].sent_to_android = sent;
    }
    pthread_mutex_unlock(&pool->lock);
}

int waycomp_ahb_pool_release(waycomp_ahb_pool_t *pool, uint64_t buffer_id, int release_fence_fd) {
    if (!pool || buffer_id == 0) {
        if (release_fence_fd >= 0) close(release_fence_fd);
        return -EINVAL;
    }

    pthread_mutex_lock(&pool->lock);
    for (int i = 0; i < WAYCOMP_AHB_POOL_CAP; i++) {
        waycomp_ahb_pool_slot_t *s = &pool->slots[i];
        if (s->allocated && s->buffer_id == buffer_id) {
            close_fd_safe(&s->release_fence_fd);
            s->release_fence_fd = release_fence_fd;
            s->in_flight_surfaceflinger = false;
            pthread_mutex_unlock(&pool->lock);
            return 0;
        }
    }
    pthread_mutex_unlock(&pool->lock);

    if (release_fence_fd >= 0) close(release_fence_fd);
    return -ENOENT;
}

void waycomp_surface_init(waycomp_wl_surface_t *surf, uint32_t id, uint32_t width, uint32_t height) {
    if (!surf) return;
    memset(surf, 0, sizeof(*surf));
    pthread_mutex_init(&surf->lock, NULL);
    surf->id = id;
    surf->pending.buffer_fd = -1;
    surf->pending.acquire_fence_fd = -1;
    surf->pending.buffer_scale = 1;
    surf->current.buffer_fd = -1;
    surf->current.acquire_fence_fd = -1;
    surf->current.buffer_scale = 1;
    waycomp_damage_init(&surf->pending.damage, (int32_t)width, (int32_t)height);
    waycomp_damage_init(&surf->current.damage, (int32_t)width, (int32_t)height);
    surf->last_configure_serial = 1;
}

void waycomp_surface_destroy(waycomp_wl_surface_t *surf) {
    if (!surf) return;
    pthread_mutex_lock(&surf->lock);
    close_fd_safe(&surf->pending.buffer_fd);
    close_fd_safe(&surf->pending.acquire_fence_fd);
    close_fd_safe(&surf->current.buffer_fd);
    close_fd_safe(&surf->current.acquire_fence_fd);
    pthread_mutex_unlock(&surf->lock);
    pthread_mutex_destroy(&surf->lock);
}

void waycomp_surface_attach_pending(waycomp_wl_surface_t *surf,
                                    bool is_dmabuf,
                                    int fd,
                                    uint32_t width,
                                    uint32_t height,
                                    uint32_t stride,
                                    uint32_t fourcc,
                                    uint64_t modifier) {
    if (!surf) {
        if (fd >= 0) close(fd);
        return;
    }
    pthread_mutex_lock(&surf->lock);
    close_fd_safe(&surf->pending.buffer_fd);
    surf->pending.has_buffer = (width > 0 && height > 0);
    surf->pending.is_dmabuf = is_dmabuf;
    surf->pending.buffer_fd = fd;
    surf->pending.width = width;
    surf->pending.height = height;
    surf->pending.stride = stride;
    surf->pending.drm_fourcc = fourcc;
    surf->pending.modifier = modifier;
    surf->pending.damage.surface_width = (int32_t)(width > INT32_MAX ? INT32_MAX : width);
    surf->pending.damage.surface_height = (int32_t)(height > INT32_MAX ? INT32_MAX : height);
    pthread_mutex_unlock(&surf->lock);
}

void waycomp_surface_set_acquire_fence(waycomp_wl_surface_t *surf, int fence_fd) {
    if (!surf) {
        if (fence_fd >= 0) close(fence_fd);
        return;
    }
    pthread_mutex_lock(&surf->lock);
    close_fd_safe(&surf->pending.acquire_fence_fd);
    surf->pending.acquire_fence_fd = fence_fd;
    pthread_mutex_unlock(&surf->lock);
}

void waycomp_surface_commit(waycomp_wl_surface_t *surf) {
    if (!surf) return;
    pthread_mutex_lock(&surf->lock);
    close_fd_safe(&surf->current.buffer_fd);
    close_fd_safe(&surf->current.acquire_fence_fd);

    surf->current = surf->pending;
    /* Clear pending FD ownership so future pending clears never double-close current FDs */
    surf->pending.buffer_fd = -1;
    surf->pending.acquire_fence_fd = -1;
    waycomp_damage_reset(&surf->pending.damage);
    surf->commit_seq++;
    pthread_mutex_unlock(&surf->lock);
}

int waycomp_surface_ack_configure(waycomp_wl_surface_t *surf, uint32_t serial) {
    if (!surf) return -EINVAL;
    pthread_mutex_lock(&surf->lock);
    if (serial == 0 || serial > surf->last_configure_serial) {
        pthread_mutex_unlock(&surf->lock);
        return -EINVAL;
    }
    surf->acked_configure_serial = serial;
    surf->xdg_configured = true;
    pthread_mutex_unlock(&surf->lock);
    return 0;
}
