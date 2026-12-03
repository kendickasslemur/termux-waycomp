#ifndef WAYCOMP_VK_BRIDGE_H
#define WAYCOMP_VK_BRIDGE_H

#include "waycomp_damage.h"
#include "waycomp_diag.h"
#include "waycomp_dmabuf.h"
#include "waycomp_drm_virt.h"
#include "waycomp_ipc.h"
#include "waycomp_wl.h"

#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>

#ifdef __ANDROID__
#include <android/hardware_buffer.h>
#include <vulkan/vulkan.h>
#include <vulkan/vulkan_android.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

#ifdef __ANDROID__
typedef struct waycomp_vk_slot_res {
    AHardwareBuffer *ahb;
    uint32_t width;
    uint32_t height;
    uint32_t stride;
    uint32_t drm_fourcc;
    uint32_t ahb_format;
    VkImage dst_image;
    VkDeviceMemory dst_memory;
    VkImage src_image;
    VkDeviceMemory src_memory;
    VkCommandBuffer cmd;
    VkFence fence;
    VkSemaphore sem_out;
    bool fence_pending;
    bool cpu_writable;
} waycomp_vk_slot_res_t;
#endif

typedef struct waycomp_vk_bridge {
    pthread_mutex_t send_lock;
    waycomp_diag_counters_t *diag;
    waycomp_drm_caps_t caps;
    waycomp_ahb_pool_t pool;
    int android_ipc_fd;
    uint64_t next_seq;
    bool initialized;
#ifdef __ANDROID__
    VkInstance instance;
    VkPhysicalDevice phys_dev;
    VkPhysicalDeviceMemoryProperties mem_props;
    VkDevice device;
    VkQueue queue;
    uint32_t queue_family;
    VkCommandPool cmd_pool;
    bool has_dmabuf_ext;
    PFN_vkGetAndroidHardwareBufferPropertiesANDROID pfn_get_ahb_props;
    PFN_vkGetSemaphoreFdKHR pfn_get_sem_fd;
    PFN_vkImportSemaphoreFdKHR pfn_import_sem_fd;
    waycomp_vk_slot_res_t vk_slots[WAYCOMP_AHB_POOL_CAP];
#endif
} waycomp_vk_bridge_t;

int waycomp_vk_bridge_init(waycomp_vk_bridge_t *bridge,
                           int android_ipc_fd,
                           waycomp_diag_counters_t *diag);

void waycomp_vk_bridge_destroy(waycomp_vk_bridge_t *bridge);

/* Updates or clears the connected Android IPC socket FD thread-safely. */
void waycomp_vk_bridge_set_ipc_fd(waycomp_vk_bridge_t *bridge, int android_ipc_fd);

/* Sends an arbitrary IPC message safely under bridge->send_lock. */
int waycomp_vk_bridge_send_packet(waycomp_vk_bridge_t *bridge,
                                  waycomp_msg_type_t type,
                                  const void *payload,
                                  uint32_t payload_size,
                                  const int *fds,
                                  size_t fd_count);

int waycomp_vk_bridge_submit_dmabuf(waycomp_vk_bridge_t *bridge,
                                     const waycomp_dmabuf_params_t *params,
                                     int acquire_fence_fd,
                                     const waycomp_damage_ring_t *damage);

int waycomp_vk_bridge_submit_shm(waycomp_vk_bridge_t *bridge,
                                 const void *pixels,
                                 uint32_t width,
                                 uint32_t height,
                                 uint32_t stride,
                                 uint32_t drm_fourcc,
                                 const waycomp_damage_ring_t *damage);

int waycomp_vk_bridge_release_buffer(waycomp_vk_bridge_t *bridge,
                                     uint64_t buffer_id,
                                     int release_fence_fd);

#ifdef __cplusplus
}
#endif

#endif /* WAYCOMP_VK_BRIDGE_H */
