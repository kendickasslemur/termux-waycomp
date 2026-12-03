#ifndef WAYCOMP_DMABUF_H
#define WAYCOMP_DMABUF_H

#include "waycomp_drm_virt.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define WAYCOMP_DMABUF_MAX_PLANES 4

typedef struct waycomp_dmabuf_plane {
    int fd;
    uint32_t offset;
    uint32_t stride;
    uint64_t modifier;
} waycomp_dmabuf_plane_t;

typedef struct waycomp_dmabuf_params {
    uint32_t width;
    uint32_t height;
    uint32_t drm_fourcc;
    uint32_t flags;
    uint32_t num_planes;
    waycomp_dmabuf_plane_t planes[WAYCOMP_DMABUF_MAX_PLANES];
} waycomp_dmabuf_params_t;

/* Validates plane geometry, overflow bounds, and format/modifier caps.
 * Never closes FDs on success; caller owns FDs. Returns 0 or -errno. */
int waycomp_dmabuf_validate_params(const waycomp_drm_caps_t *caps,
                                   const waycomp_dmabuf_params_t *params);

/* Closes all valid FDs inside params and resets them to -1. */
void waycomp_dmabuf_close_planes(waycomp_dmabuf_params_t *params);

#ifdef __cplusplus
}
#endif

#endif /* WAYCOMP_DMABUF_H */
