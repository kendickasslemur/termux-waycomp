#define _GNU_SOURCE
#include "waycomp_drm_virt.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <unistd.h>

/* Android AHardwareBuffer_Format enum values from <android/hardware_buffer.h> */
enum {
    WC_AHB_FORMAT_R8G8B8A8_UNORM = 1,
    WC_AHB_FORMAT_R8G8B8X8_UNORM = 2,
    WC_AHB_FORMAT_R5G6B5_UNORM   = 4,
    WC_AHB_FORMAT_Y8Cb8Cr8_420   = 35
};

static bool check_rw_device(const char *path) {
    return access(path, R_OK | W_OK) == 0;
}

static bool probe_any_readable(const char *const *paths, size_t count) {
    for (size_t i = 0; i < count; i++) {
        if (paths[i] && paths[i][0] && access(paths[i], R_OK) == 0) {
            return true;
        }
    }
    return false;
}

static bool probe_vulkan_loader(void) {
    static const char *const k_loader_paths[] = {
        "/data/data/com.termux/files/usr/lib/libvulkan.so",
        "/data/data/com.termux/files/usr/lib/libvulkan.so.1",
        "/system/lib64/libvulkan.so",
        "/usr/lib/aarch64-linux-gnu/libvulkan.so.1",
        "/usr/lib/x86_64-linux-gnu/libvulkan.so.1",
        "/usr/lib/libvulkan.so.1"
    };
    return probe_any_readable(k_loader_paths, sizeof(k_loader_paths) / sizeof(k_loader_paths[0]));
}

static bool probe_turnip_icd(void) {
    const char *env_icd = getenv("VK_ICD_FILENAMES");
    if (env_icd && env_icd[0] && access(env_icd, R_OK) == 0) {
        return true;
    }
    const char *env_drv = getenv("VK_DRIVER_FILES");
    if (env_drv && env_drv[0] && access(env_drv, R_OK) == 0) {
        return true;
    }
    static const char *const k_turnip_icds[] = {
        "/data/data/com.termux/files/usr/share/vulkan/icd.d/freedreno_icd.aarch64.json",
        "/usr/share/vulkan/icd.d/freedreno_icd.aarch64.json",
        "/etc/vulkan/icd.d/freedreno_icd.aarch64.json"
    };
    return probe_any_readable(k_turnip_icds, sizeof(k_turnip_icds) / sizeof(k_turnip_icds[0]));
}

static bool probe_memfd_support(void) {
#ifdef SYS_memfd_create
    int fd = (int)syscall(SYS_memfd_create, "waycomp_probe", 0);
    if (fd >= 0) {
        close(fd);
        return true;
    }
#endif
    return false;
}

static bool detect_proot_env(void) {
    if (getenv("PROOT_TMP_DIR") != NULL || getenv("PROOT_L2S_DIR") != NULL) {
        return true;
    }
    FILE *f = fopen("/proc/self/status", "r");
    if (!f) return false;
    char line[256];
    bool traced = false;
    while (fgets(line, sizeof(line), f)) {
        if (strncmp(line, "TracerPid:", 10) == 0) {
            int pid = atoi(line + 10);
            if (pid > 0) traced = true;
            break;
        }
    }
    fclose(f);
    return traced;
}

uint32_t waycomp_drm_fourcc_to_ahb(uint32_t drm_fourcc) {
    switch (drm_fourcc) {
        case WAYCOMP_DRM_FORMAT_ABGR8888:
        case WAYCOMP_DRM_FORMAT_ARGB8888:
            return WC_AHB_FORMAT_R8G8B8A8_UNORM;
        case WAYCOMP_DRM_FORMAT_XBGR8888:
        case WAYCOMP_DRM_FORMAT_XRGB8888:
            return WC_AHB_FORMAT_R8G8B8X8_UNORM;
        case WAYCOMP_DRM_FORMAT_RGB565:
            return WC_AHB_FORMAT_R5G6B5_UNORM;
        case WAYCOMP_DRM_FORMAT_NV12:
            return WC_AHB_FORMAT_Y8Cb8Cr8_420;
        default:
            return 0;
    }
}

void waycomp_drm_probe_caps(waycomp_drm_caps_t *caps) {
    if (!caps) return;
    memset(caps, 0, sizeof(*caps));

    caps->kgsl_node_exists = (access("/dev/kgsl-3d0", F_OK) == 0);
    caps->kgsl_node_accessible = check_rw_device("/dev/kgsl-3d0");
    caps->drm_render_node_accessible = check_rw_device("/dev/dri/renderD128");
    /* Never lie about KMS master: Android SurfaceFlinger owns display hardware. */
    caps->drm_kms_master_available = false;
    caps->ashmem_accessible = check_rw_device("/dev/ashmem");
    caps->memfd_available = probe_memfd_support();
    caps->proot_detected = detect_proot_env();
    caps->vulkan_loader_found = probe_vulkan_loader();
    caps->turnip_icd_found = probe_turnip_icd();

#ifdef __ANDROID__
    caps->ahb_export_supported = true;
    caps->explicit_sync_supported = true;
#else
    caps->ahb_export_supported = false;
    caps->explicit_sync_supported = caps->drm_render_node_accessible || caps->kgsl_node_accessible;
#endif

    caps->dmabuf_import_supported = caps->kgsl_node_accessible || caps->drm_render_node_accessible;

    if (caps->kgsl_node_accessible) {
        snprintf(caps->gpu_driver_name, sizeof(caps->gpu_driver_name), "turnip-kgsl");
    } else if (caps->drm_render_node_accessible) {
        snprintf(caps->gpu_driver_name, sizeof(caps->gpu_driver_name), "drm-render");
    } else {
        snprintf(caps->gpu_driver_name, sizeof(caps->gpu_driver_name), "none-no-hw-node");
    }

    /* Advertise only formats with validated AHB & Vulkan mapping. */
    static const uint32_t k_supported_fourccs[] = {
        WAYCOMP_DRM_FORMAT_ARGB8888,
        WAYCOMP_DRM_FORMAT_XRGB8888,
        WAYCOMP_DRM_FORMAT_ABGR8888,
        WAYCOMP_DRM_FORMAT_XBGR8888,
        WAYCOMP_DRM_FORMAT_RGB565
    };

    for (size_t i = 0; i < sizeof(k_supported_fourccs) / sizeof(k_supported_fourccs[0]); i++) {
        uint32_t f = k_supported_fourccs[i];
        caps->formats[caps->format_count++] = (waycomp_format_entry_t){
            .drm_fourcc = f,
            .modifier = WAYCOMP_DRM_FORMAT_MOD_LINEAR,
            .ahb_format = waycomp_drm_fourcc_to_ahb(f),
            .external_only = false
        };
    }
}

bool waycomp_drm_is_format_supported(const waycomp_drm_caps_t *caps,
                                     uint32_t drm_fourcc,
                                     uint64_t modifier) {
    if (!caps) return false;
    for (size_t i = 0; i < caps->format_count; i++) {
        if (caps->formats[i].drm_fourcc == drm_fourcc &&
            (modifier == WAYCOMP_DRM_FORMAT_MOD_INVALID ||
             caps->formats[i].modifier == modifier)) {
            return true;
        }
    }
    return false;
}
