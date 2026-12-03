#ifndef WAYCOMP_DRM_VIRT_H
#define WAYCOMP_DRM_VIRT_H

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Standard DRM fourcc definitions (matching drm_fourcc.h) */
#define WAYCOMP_FOURCC(a, b, c, d) \
    ((uint32_t)(a) | ((uint32_t)(b) << 8) | ((uint32_t)(c) << 16) | ((uint32_t)(d) << 24))

#define WAYCOMP_DRM_FORMAT_XRGB8888 WAYCOMP_FOURCC('X', 'R', '2', '4')
#define WAYCOMP_DRM_FORMAT_ARGB8888 WAYCOMP_FOURCC('A', 'R', '2', '4')
#define WAYCOMP_DRM_FORMAT_XBGR8888 WAYCOMP_FOURCC('X', 'B', '2', '4')
#define WAYCOMP_DRM_FORMAT_ABGR8888 WAYCOMP_FOURCC('A', 'B', '2', '4')
#define WAYCOMP_DRM_FORMAT_RGB565   WAYCOMP_FOURCC('R', 'G', '1', '6')
#define WAYCOMP_DRM_FORMAT_NV12     WAYCOMP_FOURCC('N', 'V', '1', '2')

#define WAYCOMP_DRM_FORMAT_MOD_LINEAR 0ULL
#define WAYCOMP_DRM_FORMAT_MOD_INVALID 0x00ffffffffffffffULL

typedef struct waycomp_format_entry {
    uint32_t drm_fourcc;
    uint64_t modifier;
    uint32_t ahb_format;
    bool external_only;
} waycomp_format_entry_t;

typedef struct waycomp_drm_caps {
    bool kgsl_node_exists;
    bool kgsl_node_accessible;
    bool drm_render_node_accessible;
    bool drm_kms_master_available; /* Always false without root/custom kernel */
    bool ashmem_accessible;
    bool memfd_available;
    bool proot_detected;
    bool vulkan_loader_found;
    bool turnip_icd_found;
    bool explicit_sync_supported;
    bool dmabuf_import_supported;
    bool ahb_export_supported;
    char gpu_driver_name[64];
    size_t format_count;
    waycomp_format_entry_t formats[16];
} waycomp_drm_caps_t;

/* Probes actual host environment and populates ONLY genuinely supported caps. */
void waycomp_drm_probe_caps(waycomp_drm_caps_t *caps);

/* Checks whether a requested (fourcc, modifier) pair is genuinely supported. */
bool waycomp_drm_is_format_supported(const waycomp_drm_caps_t *caps,
                                     uint32_t drm_fourcc,
                                     uint64_t modifier);

/* Maps a DRM fourcc to Android AHardwareBuffer_Format integer (or 0 if unsupported). */
uint32_t waycomp_drm_fourcc_to_ahb(uint32_t drm_fourcc);

#ifdef __cplusplus
}
#endif

#endif /* WAYCOMP_DRM_VIRT_H */
