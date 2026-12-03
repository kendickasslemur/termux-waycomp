#include "waycomp_dmabuf.h"

#include <errno.h>
#include <sys/stat.h>
#include <unistd.h>

int waycomp_dmabuf_validate_params(const waycomp_drm_caps_t *caps,
                                   const waycomp_dmabuf_params_t *params) {
    if (!caps || !params) return -EINVAL;
    if (params->width == 0 || params->height == 0) return -EINVAL;
    if (params->width > 16384 || params->height > 16384) return -EINVAL;
    if (params->num_planes == 0 || params->num_planes > WAYCOMP_DMABUF_MAX_PLANES) {
        return -EINVAL;
    }

    uint64_t mod0 = params->planes[0].modifier;
    if (!waycomp_drm_is_format_supported(caps, params->drm_fourcc, mod0)) {
        return -ENOTSUP;
    }

    for (uint32_t i = 0; i < params->num_planes; i++) {
        const waycomp_dmabuf_plane_t *pl = &params->planes[i];
        if (pl->fd < 0) return -EBADF;
        if (pl->stride == 0) return -EINVAL;
        if (pl->modifier != mod0) return -EINVAL;

        /* Overflow-safe plane span check: offset + stride * height <= 4 GiB */
        uint64_t span = 0;
        uint64_t end = 0;
        if (__builtin_mul_overflow((uint64_t)pl->stride, (uint64_t)params->height, &span) ||
            __builtin_add_overflow((uint64_t)pl->offset, span, &end) ||
            end > (uint64_t)UINT32_MAX) {
            return -EOVERFLOW;
        }

        /* Verify minimum stride on plane 0 */
        if (i == 0) {
            uint64_t bpp = (params->drm_fourcc == WAYCOMP_DRM_FORMAT_RGB565) ? 2ULL : 4ULL;
            uint64_t min_stride = 0;
            if (__builtin_mul_overflow((uint64_t)params->width, bpp, &min_stride) ||
                (uint64_t)pl->stride < min_stride) {
                return -EINVAL;
            }
        }

        /* If the FD is a seekable memfd/dma-buf with known size, verify backing size >= end */
        struct stat st;
        if (fstat(pl->fd, &st) == 0 && st.st_size > 0) {
            if ((uint64_t)st.st_size < end) {
                return -EINVAL;
            }
        }
    }

    return 0;
}

void waycomp_dmabuf_close_planes(waycomp_dmabuf_params_t *params) {
    if (!params) return;
    for (uint32_t i = 0; i < WAYCOMP_DMABUF_MAX_PLANES; i++) {
        if (params->planes[i].fd >= 0) {
            close(params->planes[i].fd);
            params->planes[i].fd = -1;
        }
    }
}
