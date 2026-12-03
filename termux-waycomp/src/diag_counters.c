#include "waycomp_diag.h"
#include <stdio.h>
#include <string.h>

static uint64_t overflow_safe_ema8(uint64_t ema, uint64_t sample) {
    if (ema == 0) return sample;
    /* Compute (7 * ema + sample) / 8 without multiplying ema by 7 (cannot overflow uint64_t). */
    return ema - (ema >> 3) + (sample >> 3) + (((ema & 7u) * 7u + (sample & 7u)) >> 3);
}

static void json_escape_copy(const char *src, char *dst, size_t dst_sz) {
    if (!dst || dst_sz == 0) return;
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t j = 0;
    for (size_t i = 0; src[i] != '\0' && j + 1 < dst_sz; i++) {
        unsigned char c = (unsigned char)src[i];
        if (c == '"' || c == '\\') {
            if (j + 2 >= dst_sz) break;
            dst[j++] = '\\';
            dst[j++] = (char)c;
        } else if (c < 0x20) {
            dst[j++] = ' ';
        } else {
            dst[j++] = (char)c;
        }
    }
    dst[j] = '\0';
}

void waycomp_diag_init(waycomp_diag_counters_t *diag,
                       waycomp_render_backend_t backend,
                       const char *gpu_name) {
    if (!diag) return;
    memset(diag, 0, sizeof(*diag));
    pthread_mutex_init(&diag->lock, NULL);
    diag->active_backend = backend;
    if (gpu_name) {
        snprintf(diag->active_gpu, sizeof(diag->active_gpu), "%s", gpu_name);
    } else {
        snprintf(diag->active_gpu, sizeof(diag->active_gpu), "unknown");
    }
}

void waycomp_diag_destroy(waycomp_diag_counters_t *diag) {
    if (!diag) return;
    pthread_mutex_destroy(&diag->lock);
}

void waycomp_diag_record_frame(waycomp_diag_counters_t *diag,
                               uint64_t cpu_copies,
                               uint64_t gpu_copies,
                               uint64_t frame_time_us,
                               uint64_t present_latency_us,
                               int dropped) {
    if (!diag) return;
    pthread_mutex_lock(&diag->lock);
    diag->total_frames++;
    if (dropped) {
        diag->dropped_frames++;
    }
    diag->cpu_copies_last_frame = cpu_copies;
    diag->gpu_copies_last_frame = gpu_copies;
    diag->total_cpu_copies += cpu_copies;
    diag->total_gpu_copies += gpu_copies;

    diag->frame_time_us_last = frame_time_us;
    diag->presentation_latency_us_last = present_latency_us;
    diag->frame_time_us_ema = overflow_safe_ema8(diag->frame_time_us_ema, frame_time_us);
    diag->presentation_latency_us_ema =
        overflow_safe_ema8(diag->presentation_latency_us_ema, present_latency_us);
    pthread_mutex_unlock(&diag->lock);
}

void waycomp_diag_record_import_failure(waycomp_diag_counters_t *diag, int err_code) {
    if (!diag) return;
    pthread_mutex_lock(&diag->lock);
    diag->dmabuf_import_failures++;
    diag->last_error_code = err_code;
    pthread_mutex_unlock(&diag->lock);
}

void waycomp_diag_set_resident_bytes(waycomp_diag_counters_t *diag, uint64_t bytes) {
    if (!diag) return;
    pthread_mutex_lock(&diag->lock);
    diag->resident_buffer_bytes = bytes;
    pthread_mutex_unlock(&diag->lock);
}

void waycomp_diag_set_backend(waycomp_diag_counters_t *diag,
                              waycomp_render_backend_t backend,
                              const char *gpu_name) {
    if (!diag) return;
    pthread_mutex_lock(&diag->lock);
    diag->active_backend = backend;
    if (gpu_name) {
        snprintf(diag->active_gpu, sizeof(diag->active_gpu), "%s", gpu_name);
    }
    pthread_mutex_unlock(&diag->lock);
}

uint64_t waycomp_diag_next_frame_seq(waycomp_diag_counters_t *diag) {
    if (!diag) return 1;
    pthread_mutex_lock(&diag->lock);
    uint64_t seq = diag->total_frames + 1;
    pthread_mutex_unlock(&diag->lock);
    return seq;
}

const char *waycomp_backend_name(waycomp_render_backend_t backend) {
    switch (backend) {
        case WAYCOMP_BACKEND_AHB_DIRECT:    return "AHB_DIRECT";
        case WAYCOMP_BACKEND_DMABUF_VK_AHB: return "DMABUF_VK_BLIT_AHB";
        case WAYCOMP_BACKEND_SHM_VK_STAGE:  return "SHM_VK_STAGING";
        case WAYCOMP_BACKEND_SW_EXPLICIT:   return "SW_EXPLICIT_FALLBACK";
        default:                            return "UNINITIALIZED";
    }
}

int waycomp_diag_format_json(waycomp_diag_counters_t *diag, char *buf, size_t buf_sz) {
    if (!diag || !buf || buf_sz == 0) return -1;

    waycomp_diag_counters_t snap;
    pthread_mutex_lock(&diag->lock);
    snap = *diag;
    pthread_mutex_unlock(&diag->lock);

    char escaped_gpu[192];
    json_escape_copy(snap.active_gpu, escaped_gpu, sizeof(escaped_gpu));

    return snprintf(
        buf,
        buf_sz,
        "{\"backend\":\"%s\",\"active_gpu\":\"%s\",\"total_frames\":%llu,"
        "\"dropped_frames\":%llu,\"cpu_copies_last_frame\":%llu,"
        "\"gpu_copies_last_frame\":%llu,\"dmabuf_import_failures\":%llu,"
        "\"ahb_alloc_failures\":%llu,\"frame_time_us_ema\":%llu,"
        "\"presentation_latency_us_ema\":%llu,\"resident_buffer_bytes\":%llu,"
        "\"last_error_code\":%d}",
        waycomp_backend_name(snap.active_backend),
        escaped_gpu,
        (unsigned long long)snap.total_frames,
        (unsigned long long)snap.dropped_frames,
        (unsigned long long)snap.cpu_copies_last_frame,
        (unsigned long long)snap.gpu_copies_last_frame,
        (unsigned long long)snap.dmabuf_import_failures,
        (unsigned long long)snap.ahb_alloc_failures,
        (unsigned long long)snap.frame_time_us_ema,
        (unsigned long long)snap.presentation_latency_us_ema,
        (unsigned long long)snap.resident_buffer_bytes,
        snap.last_error_code
    );
}
