#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "waycomp_vk_bridge.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifdef __ANDROID__
static uint32_t find_memory_type(const VkPhysicalDeviceMemoryProperties *props,
                                 uint32_t type_bits,
                                 VkMemoryPropertyFlags required) {
    for (uint32_t i = 0; i < props->memoryTypeCount; i++) {
        if ((type_bits & (1u << i)) &&
            (props->memoryTypes[i].propertyFlags & required) == required) {
            return i;
        }
    }
    return UINT32_MAX;
}

static VkFormat drm_fourcc_to_src_vk_format(uint32_t fourcc) {
    switch (fourcc) {
        case WAYCOMP_DRM_FORMAT_ABGR8888:
        case WAYCOMP_DRM_FORMAT_XBGR8888:
            return VK_FORMAT_R8G8B8A8_UNORM;
        case WAYCOMP_DRM_FORMAT_ARGB8888:
        case WAYCOMP_DRM_FORMAT_XRGB8888:
            return VK_FORMAT_B8G8R8A8_UNORM;
        case WAYCOMP_DRM_FORMAT_RGB565:
            return VK_FORMAT_R5G6B5_UNORM_PACK16;
        default:
            return VK_FORMAT_UNDEFINED;
    }
}

static VkFormat drm_fourcc_to_dst_vk_format(uint32_t fourcc) {
    switch (fourcc) {
        case WAYCOMP_DRM_FORMAT_ABGR8888:
        case WAYCOMP_DRM_FORMAT_XBGR8888:
        case WAYCOMP_DRM_FORMAT_ARGB8888:
        case WAYCOMP_DRM_FORMAT_XRGB8888:
            return VK_FORMAT_R8G8B8A8_UNORM;
        case WAYCOMP_DRM_FORMAT_RGB565:
            return VK_FORMAT_R5G6B5_UNORM_PACK16;
        default:
            return VK_FORMAT_UNDEFINED;
    }
}

static void destroy_slot_src(VkDevice dev, waycomp_vk_slot_res_t *slot) {
    if (dev == VK_NULL_HANDLE || !slot) return;
    if (slot->src_image != VK_NULL_HANDLE) {
        vkDestroyImage(dev, slot->src_image, NULL);
        slot->src_image = VK_NULL_HANDLE;
    }
    if (slot->src_memory != VK_NULL_HANDLE) {
        vkFreeMemory(dev, slot->src_memory, NULL);
        slot->src_memory = VK_NULL_HANDLE;
    }
}

static void destroy_slot_all(VkDevice dev, VkCommandPool cmd_pool, waycomp_vk_slot_res_t *slot) {
    if (!slot) return;
    if (dev != VK_NULL_HANDLE) {
        if (slot->fence_pending && slot->fence != VK_NULL_HANDLE) {
            vkWaitForFences(dev, 1, &slot->fence, VK_TRUE, 2000000000ULL);
            slot->fence_pending = false;
        }
        destroy_slot_src(dev, slot);
        if (slot->dst_image != VK_NULL_HANDLE) {
            vkDestroyImage(dev, slot->dst_image, NULL);
            slot->dst_image = VK_NULL_HANDLE;
        }
        if (slot->dst_memory != VK_NULL_HANDLE) {
            vkFreeMemory(dev, slot->dst_memory, NULL);
            slot->dst_memory = VK_NULL_HANDLE;
        }
        if (slot->sem_out != VK_NULL_HANDLE) {
            vkDestroySemaphore(dev, slot->sem_out, NULL);
            slot->sem_out = VK_NULL_HANDLE;
        }
        if (slot->fence != VK_NULL_HANDLE) {
            vkDestroyFence(dev, slot->fence, NULL);
            slot->fence = VK_NULL_HANDLE;
        }
        if (slot->cmd != VK_NULL_HANDLE && cmd_pool != VK_NULL_HANDLE) {
            vkFreeCommandBuffers(dev, cmd_pool, 1, &slot->cmd);
            slot->cmd = VK_NULL_HANDLE;
        }
    }
    if (slot->ahb) {
        AHardwareBuffer_release(slot->ahb);
        slot->ahb = NULL;
    }
    memset(slot, 0, sizeof(*slot));
}

static int ensure_slot_ahb_and_vk(waycomp_vk_bridge_t *bridge,
                                  int slot_idx,
                                  uint32_t width,
                                  uint32_t height,
                                  uint32_t drm_fourcc,
                                  bool cpu_writable) {
    if (!bridge || slot_idx < 0 || slot_idx >= WAYCOMP_AHB_POOL_CAP) return -EINVAL;
    waycomp_vk_slot_res_t *res = &bridge->vk_slots[slot_idx];

    if (res->fence_pending && res->fence != VK_NULL_HANDLE) {
        vkWaitForFences(bridge->device, 1, &res->fence, VK_TRUE, 2000000000ULL);
        vkResetFences(bridge->device, 1, &res->fence);
        res->fence_pending = false;
    }
    destroy_slot_src(bridge->device, res);

    if (res->ahb && res->width == width && res->height == height &&
        res->drm_fourcc == drm_fourcc && (!cpu_writable || res->cpu_writable)) {
        return 0;
    }

    /* Reallocate AHB and its bound VkImage for the new geometry/format */
    if (res->dst_image != VK_NULL_HANDLE) {
        vkDestroyImage(bridge->device, res->dst_image, NULL);
        res->dst_image = VK_NULL_HANDLE;
    }
    if (res->dst_memory != VK_NULL_HANDLE) {
        vkFreeMemory(bridge->device, res->dst_memory, NULL);
        res->dst_memory = VK_NULL_HANDLE;
    }
    if (res->ahb) {
        AHardwareBuffer_release(res->ahb);
        res->ahb = NULL;
    }
    /* Force re-registration with Android when the backing AHB changes. */
    waycomp_ahb_pool_mark_sent(&bridge->pool, slot_idx, bridge->pool.slots[slot_idx].buffer_id, false);

    uint32_t ahb_fmt = waycomp_drm_fourcc_to_ahb(drm_fourcc);
    VkFormat vk_fmt = drm_fourcc_to_dst_vk_format(drm_fourcc);
    if (ahb_fmt == 0 || vk_fmt == VK_FORMAT_UNDEFINED) return -ENOTSUP;

    uint64_t usage = AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE |
                     AHARDWAREBUFFER_USAGE_GPU_FRAMEBUFFER |
                     AHARDWAREBUFFER_USAGE_COMPOSER_OVERLAY;
    if (cpu_writable) {
        usage |= AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN;
    }

    AHardwareBuffer_Desc desc = {
        .width = width,
        .height = height,
        .layers = 1,
        .format = ahb_fmt,
        .usage = usage,
        .stride = 0,
        .rfu0 = 0,
        .rfu1 = 0
    };
    if (AHardwareBuffer_allocate(&desc, &res->ahb) != 0 || !res->ahb) {
        res->ahb = NULL;
        return -ENOMEM;
    }
    res->cpu_writable = cpu_writable;
    AHardwareBuffer_Desc actual_desc;
    memset(&actual_desc, 0, sizeof(actual_desc));
    AHardwareBuffer_describe(res->ahb, &actual_desc);

    VkExternalMemoryImageCreateInfo ext_ici = {
        .sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO,
        .handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_ANDROID_HARDWARE_BUFFER_BIT_ANDROID
    };
    VkImageCreateInfo ici = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .pNext = &ext_ici,
        .imageType = VK_IMAGE_TYPE_2D,
        .format = vk_fmt,
        .extent = { width, height, 1 },
        .mipLevels = 1,
        .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_OPTIMAL,
        .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED
    };
    if (vkCreateImage(bridge->device, &ici, NULL, &res->dst_image) != VK_SUCCESS) {
        AHardwareBuffer_release(res->ahb);
        res->ahb = NULL;
        return -EIO;
    }

    VkAndroidHardwareBufferPropertiesANDROID ahb_props = {
        .sType = VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_PROPERTIES_ANDROID
    };
    if (!bridge->pfn_get_ahb_props ||
        bridge->pfn_get_ahb_props(bridge->device, res->ahb, &ahb_props) != VK_SUCCESS) {
        vkDestroyImage(bridge->device, res->dst_image, NULL);
        res->dst_image = VK_NULL_HANDLE;
        AHardwareBuffer_release(res->ahb);
        res->ahb = NULL;
        return -EIO;
    }

    uint32_t mem_idx = find_memory_type(&bridge->mem_props, ahb_props.memoryTypeBits, 0);
    if (mem_idx == UINT32_MAX) {
        vkDestroyImage(bridge->device, res->dst_image, NULL);
        res->dst_image = VK_NULL_HANDLE;
        AHardwareBuffer_release(res->ahb);
        res->ahb = NULL;
        return -ENOTSUP;
    }

    VkImportAndroidHardwareBufferInfoANDROID import_ahb = {
        .sType = VK_STRUCTURE_TYPE_IMPORT_ANDROID_HARDWARE_BUFFER_INFO_ANDROID,
        .buffer = res->ahb
    };
    VkMemoryDedicatedAllocateInfo ded_alloc = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO,
        .pNext = &import_ahb,
        .image = res->dst_image
    };
    VkMemoryAllocateInfo mai = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .pNext = &ded_alloc,
        .allocationSize = ahb_props.allocationSize,
        .memoryTypeIndex = mem_idx
    };
    if (vkAllocateMemory(bridge->device, &mai, NULL, &res->dst_memory) != VK_SUCCESS ||
        vkBindImageMemory(bridge->device, res->dst_image, res->dst_memory, 0) != VK_SUCCESS) {
        if (res->dst_memory != VK_NULL_HANDLE) {
            vkFreeMemory(bridge->device, res->dst_memory, NULL);
            res->dst_memory = VK_NULL_HANDLE;
        }
        vkDestroyImage(bridge->device, res->dst_image, NULL);
        res->dst_image = VK_NULL_HANDLE;
        AHardwareBuffer_release(res->ahb);
        res->ahb = NULL;
        return -EIO;
    }

    if (res->cmd == VK_NULL_HANDLE) {
        VkCommandBufferAllocateInfo cbai = {
            .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
            .commandPool = bridge->cmd_pool,
            .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
            .commandBufferCount = 1
        };
        if (vkAllocateCommandBuffers(bridge->device, &cbai, &res->cmd) != VK_SUCCESS) {
            return -ENOMEM;
        }
    }
    if (res->fence == VK_NULL_HANDLE) {
        VkFenceCreateInfo fci = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
        if (vkCreateFence(bridge->device, &fci, NULL, &res->fence) != VK_SUCCESS) {
            return -ENOMEM;
        }
    }
    if (res->sem_out == VK_NULL_HANDLE) {
        VkExportSemaphoreCreateInfo esci = {
            .sType = VK_STRUCTURE_TYPE_EXPORT_SEMAPHORE_CREATE_INFO,
            .handleTypes = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_SYNC_FD_BIT
        };
        VkSemaphoreCreateInfo sci = {
            .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO,
            .pNext = &esci
        };
        if (vkCreateSemaphore(bridge->device, &sci, NULL, &res->sem_out) != VK_SUCCESS) {
            return -ENOMEM;
        }
    }

    res->width = width;
    res->height = height;
    res->stride = actual_desc.stride > 0 ? actual_desc.stride : width;
    res->drm_fourcc = drm_fourcc;
    res->ahb_format = ahb_fmt;
    return 0;
}

static int gpu_blit_dmabuf_to_slot(waycomp_vk_bridge_t *bridge,
                                   int slot_idx,
                                   const waycomp_dmabuf_params_t *params,
                                   int acquire_fence_fd,
                                   const waycomp_damage_ring_t *damage,
                                   int *out_sync_fd) {
    *out_sync_fd = -1;
    if (!bridge->has_dmabuf_ext) return -ENOTSUP;
    waycomp_vk_slot_res_t *res = &bridge->vk_slots[slot_idx];
    VkFormat vk_fmt = drm_fourcc_to_src_vk_format(params->drm_fourcc);
    if (vk_fmt == VK_FORMAT_UNDEFINED) return -ENOTSUP;

    int dup_dmabuf_fd = fcntl(params->planes[0].fd, F_DUPFD_CLOEXEC, 0);
    if (dup_dmabuf_fd < 0) return -errno;

    VkExternalMemoryImageCreateInfo ext_src_ici = {
        .sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO,
        .handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT
    };
    VkImageCreateInfo src_ici = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
        .pNext = &ext_src_ici,
        .imageType = VK_IMAGE_TYPE_2D,
        .format = vk_fmt,
        .extent = { params->width, params->height, 1 },
        .mipLevels = 1,
        .arrayLayers = 1,
        .samples = VK_SAMPLE_COUNT_1_BIT,
        .tiling = VK_IMAGE_TILING_LINEAR,
        .usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
        .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
        .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED
    };
    if (vkCreateImage(bridge->device, &src_ici, NULL, &res->src_image) != VK_SUCCESS) {
        close(dup_dmabuf_fd);
        return -EIO;
    }

    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(bridge->device, res->src_image, &req);
    uint32_t mem_idx = find_memory_type(&bridge->mem_props, req.memoryTypeBits, 0);
    if (mem_idx == UINT32_MAX) {
        close(dup_dmabuf_fd);
        destroy_slot_src(bridge->device, res);
        return -ENOTSUP;
    }

    uint64_t min_size = (uint64_t)params->planes[0].offset +
                        (uint64_t)params->planes[0].stride * (uint64_t)params->height;
    VkDeviceSize alloc_sz = req.size > min_size ? req.size : (VkDeviceSize)min_size;

    VkImportMemoryFdInfoKHR import_fd = {
        .sType = VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR,
        .handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT,
        .fd = dup_dmabuf_fd
    };
    VkMemoryDedicatedAllocateInfo ded_src = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO,
        .pNext = &import_fd,
        .image = res->src_image
    };
    VkMemoryAllocateInfo mai = {
        .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
        .pNext = &ded_src,
        .allocationSize = alloc_sz,
        .memoryTypeIndex = mem_idx
    };
    if (vkAllocateMemory(bridge->device, &mai, NULL, &res->src_memory) != VK_SUCCESS) {
        close(dup_dmabuf_fd);
        destroy_slot_src(bridge->device, res);
        return -EIO;
    }
    /* Ownership of dup_dmabuf_fd transferred to Vulkan on vkAllocateMemory success */
    if (vkBindImageMemory(bridge->device, res->src_image, res->src_memory,
                          params->planes[0].offset) != VK_SUCCESS) {
        destroy_slot_src(bridge->device, res);
        return -EIO;
    }

    VkSemaphore wait_sem = VK_NULL_HANDLE;
    if (acquire_fence_fd >= 0 && bridge->pfn_import_sem_fd) {
        VkSemaphoreCreateInfo wsci = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
        if (vkCreateSemaphore(bridge->device, &wsci, NULL, &wait_sem) == VK_SUCCESS) {
            int dup_fence = fcntl(acquire_fence_fd, F_DUPFD_CLOEXEC, 0);
            if (dup_fence >= 0) {
                VkImportSemaphoreFdInfoKHR isfi = {
                    .sType = VK_STRUCTURE_TYPE_IMPORT_SEMAPHORE_FD_INFO_KHR,
                    .semaphore = wait_sem,
                    .flags = VK_SEMAPHORE_IMPORT_TEMPORARY_BIT,
                    .handleType = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_SYNC_FD_BIT,
                    .fd = dup_fence
                };
                if (bridge->pfn_import_sem_fd(bridge->device, &isfi) != VK_SUCCESS) {
                    close(dup_fence);
                    vkDestroySemaphore(bridge->device, wait_sem, NULL);
                    wait_sem = VK_NULL_HANDLE;
                }
            } else {
                vkDestroySemaphore(bridge->device, wait_sem, NULL);
                wait_sem = VK_NULL_HANDLE;
            }
        }
    }

    vkResetCommandBuffer(res->cmd, 0);
    VkCommandBufferBeginInfo cbi = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
        .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT
    };
    vkBeginCommandBuffer(res->cmd, &cbi);

    VkImageMemoryBarrier pre[2] = {
        {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .srcAccessMask = 0,
            .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
            .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
            .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = res->src_image,
            .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 }
        },
        {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .srcAccessMask = 0,
            .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
            .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
            .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = res->dst_image,
            .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 }
        }
    };
    vkCmdPipelineBarrier(res->cmd,
                         VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT,
                         0, 0, NULL, 0, NULL, 2, pre);

    waycomp_rect_t rects[WAYCOMP_MAX_DAMAGE_RECTS];
    uint32_t rcount = damage ? waycomp_damage_export(damage, rects, WAYCOMP_MAX_DAMAGE_RECTS) : 0;
    VkImageBlit blits[WAYCOMP_MAX_DAMAGE_RECTS];
    uint32_t blit_count = 0;
    for (uint32_t i = 0; i < rcount; i++) {
        if (rects[i].width <= 0 || rects[i].height <= 0) continue;
        int64_t rx0 = rects[i].x < 0 ? 0 : (int64_t)rects[i].x;
        int64_t ry0 = rects[i].y < 0 ? 0 : (int64_t)rects[i].y;
        int64_t rx1 = (int64_t)rects[i].x + (int64_t)rects[i].width;
        int64_t ry1 = (int64_t)rects[i].y + (int64_t)rects[i].height;
        if (rx1 > (int64_t)params->width) rx1 = (int64_t)params->width;
        if (ry1 > (int64_t)params->height) ry1 = (int64_t)params->height;
        if (rx1 <= rx0 || ry1 <= ry0) continue;
        int32_t x0 = (int32_t)rx0;
        int32_t y0 = (int32_t)ry0;
        int32_t x1 = (int32_t)rx1;
        int32_t y1 = (int32_t)ry1;
        blits[blit_count++] = (VkImageBlit){
            .srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
            .srcOffsets = { { x0, y0, 0 }, { x1, y1, 1 } },
            .dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
            .dstOffsets = { { x0, y0, 0 }, { x1, y1, 1 } }
        };
    }
    if (blit_count == 0) {
        blits[0] = (VkImageBlit){
            .srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
            .srcOffsets = { { 0, 0, 0 }, { (int32_t)params->width, (int32_t)params->height, 1 } },
            .dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 },
            .dstOffsets = { { 0, 0, 0 }, { (int32_t)params->width, (int32_t)params->height, 1 } }
        };
        blit_count = 1;
    }
    vkCmdBlitImage(res->cmd,
                   res->src_image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                   res->dst_image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                   blit_count, blits, VK_FILTER_NEAREST);

    VkImageMemoryBarrier post = {
        .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
        .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
        .dstAccessMask = 0,
        .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .newLayout = VK_IMAGE_LAYOUT_GENERAL,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = res->dst_image,
        .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 }
    };
    vkCmdPipelineBarrier(res->cmd,
                         VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                         0, 0, NULL, 0, NULL, 1, &post);
    vkEndCommandBuffer(res->cmd);

    VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
    VkSubmitInfo si = {
        .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
        .waitSemaphoreCount = (wait_sem != VK_NULL_HANDLE) ? 1u : 0u,
        .pWaitSemaphores = (wait_sem != VK_NULL_HANDLE) ? &wait_sem : NULL,
        .pWaitDstStageMask = (wait_sem != VK_NULL_HANDLE) ? &wait_stage : NULL,
        .commandBufferCount = 1,
        .pCommandBuffers = &res->cmd,
        .signalSemaphoreCount = 1,
        .pSignalSemaphores = &res->sem_out
    };
    VkResult sub_rc = vkQueueSubmit(bridge->queue, 1, &si, res->fence);
    if (wait_sem != VK_NULL_HANDLE) {
        if (sub_rc == VK_SUCCESS) {
            vkWaitForFences(bridge->device, 1, &res->fence, VK_TRUE, 2000000000ULL);
            vkResetFences(bridge->device, 1, &res->fence);
            destroy_slot_src(bridge->device, res);
            res->fence_pending = false;
        }
        vkDestroySemaphore(bridge->device, wait_sem, NULL);
    } else if (sub_rc == VK_SUCCESS) {
        res->fence_pending = true;
    }

    if (sub_rc != VK_SUCCESS) {
        destroy_slot_src(bridge->device, res);
        return -EIO;
    }

    if (bridge->pfn_get_sem_fd) {
        VkSemaphoreGetFdInfoKHR gfi = {
            .sType = VK_STRUCTURE_TYPE_SEMAPHORE_GET_FD_INFO_KHR,
            .semaphore = res->sem_out,
            .handleType = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_SYNC_FD_BIT
        };
        int sync_fd = -1;
        if (bridge->pfn_get_sem_fd(bridge->device, &gfi, &sync_fd) == VK_SUCCESS && sync_fd >= 0) {
            *out_sync_fd = sync_fd;
        }
    }
    return 0;
}
#endif /* __ANDROID__ */

int waycomp_vk_bridge_init(waycomp_vk_bridge_t *bridge,
                           int android_ipc_fd,
                           waycomp_diag_counters_t *diag) {
    if (!bridge || !diag) return -EINVAL;
    memset(bridge, 0, sizeof(*bridge));
    pthread_mutex_init(&bridge->send_lock, NULL);
    bridge->android_ipc_fd = android_ipc_fd;
    bridge->diag = diag;
    bridge->next_seq = 1;

    waycomp_drm_probe_caps(&bridge->caps);
    waycomp_ahb_pool_init(&bridge->pool, diag);
    const char *allow_sw = getenv("WAYCOMP_ALLOW_SW_RENDER");

    if (!bridge->caps.kgsl_node_accessible && !bridge->caps.drm_render_node_accessible) {
        if (!allow_sw || strcmp(allow_sw, "1") != 0) {
            waycomp_diag_set_backend(diag, WAYCOMP_BACKEND_UNINITIALIZED, "none (hw node missing)");
            waycomp_diag_record_import_failure(diag, -ENODEV);
            waycomp_ahb_pool_destroy(&bridge->pool);
            pthread_mutex_destroy(&bridge->send_lock);
            return -ENODEV;
        }
        waycomp_diag_set_backend(diag, WAYCOMP_BACKEND_SW_EXPLICIT, "explicit-sw-fallback");
        bridge->initialized = true;
        return 0;
    }

#ifdef __ANDROID__
    VkApplicationInfo app_info = {
        .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
        .pApplicationName = "termux-waycompd",
        .applicationVersion = VK_MAKE_VERSION(0, 1, 0),
        .apiVersion = VK_API_VERSION_1_1
    };
    const char *inst_exts[] = {
        VK_KHR_EXTERNAL_MEMORY_CAPABILITIES_EXTENSION_NAME,
        VK_KHR_EXTERNAL_SEMAPHORE_CAPABILITIES_EXTENSION_NAME
    };
    VkInstanceCreateInfo ici = {
        .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
        .pApplicationInfo = &app_info,
        .enabledExtensionCount = 2,
        .ppEnabledExtensionNames = inst_exts
    };
    if (vkCreateInstance(&ici, NULL, &bridge->instance) != VK_SUCCESS) {
        waycomp_diag_record_import_failure(diag, -EIO);
        waycomp_ahb_pool_destroy(&bridge->pool);
        pthread_mutex_destroy(&bridge->send_lock);
        return -EIO;
    }

    uint32_t gpu_count = 0;
    vkEnumeratePhysicalDevices(bridge->instance, &gpu_count, NULL);
    if (gpu_count == 0) {
        vkDestroyInstance(bridge->instance, NULL);
        waycomp_ahb_pool_destroy(&bridge->pool);
        pthread_mutex_destroy(&bridge->send_lock);
        return -ENODEV;
    }
    VkPhysicalDevice gpus[8];
    if (gpu_count > 8) gpu_count = 8;
    vkEnumeratePhysicalDevices(bridge->instance, &gpu_count, gpus);

    VkPhysicalDevice chosen = VK_NULL_HANDLE;
    VkPhysicalDeviceProperties props;
    for (uint32_t i = 0; i < gpu_count; i++) {
        vkGetPhysicalDeviceProperties(gpus[i], &props);
        if (props.deviceType != VK_PHYSICAL_DEVICE_TYPE_CPU) {
            chosen = gpus[i];
            break;
        }
    }
    if (chosen == VK_NULL_HANDLE) {
        if (allow_sw && strcmp(allow_sw, "1") == 0) {
            chosen = gpus[0];
            vkGetPhysicalDeviceProperties(chosen, &props);
            waycomp_diag_set_backend(diag, WAYCOMP_BACKEND_SW_EXPLICIT, props.deviceName);
        } else {
            vkDestroyInstance(bridge->instance, NULL);
            waycomp_ahb_pool_destroy(&bridge->pool);
            pthread_mutex_destroy(&bridge->send_lock);
            return -ENODEV;
        }
    } else {
        waycomp_diag_set_backend(diag, WAYCOMP_BACKEND_DMABUF_VK_AHB, props.deviceName);
    }
    bridge->phys_dev = chosen;
    vkGetPhysicalDeviceMemoryProperties(bridge->phys_dev, &bridge->mem_props);

    uint32_t qf_count = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(bridge->phys_dev, &qf_count, NULL);
    if (qf_count == 0) {
        vkDestroyInstance(bridge->instance, NULL);
        waycomp_ahb_pool_destroy(&bridge->pool);
        pthread_mutex_destroy(&bridge->send_lock);
        return -ENODEV;
    }
    VkQueueFamilyProperties qfs[16];
    if (qf_count > 16) qf_count = 16;
    vkGetPhysicalDeviceQueueFamilyProperties(bridge->phys_dev, &qf_count, qfs);
    bridge->queue_family = 0;
    for (uint32_t i = 0; i < qf_count; i++) {
        if (qfs[i].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_TRANSFER_BIT)) {
            bridge->queue_family = i;
            break;
        }
    }

    float prio = 1.0f;
    VkDeviceQueueCreateInfo qci = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
        .queueFamilyIndex = bridge->queue_family,
        .queueCount = 1,
        .pQueuePriorities = &prio
    };
    uint32_t ext_count = 0;
    vkEnumerateDeviceExtensionProperties(bridge->phys_dev, NULL, &ext_count, NULL);
    VkExtensionProperties *avail_exts = ext_count > 0 ? calloc(ext_count, sizeof(VkExtensionProperties)) : NULL;
    if (avail_exts) {
        vkEnumerateDeviceExtensionProperties(bridge->phys_dev, NULL, &ext_count, avail_exts);
    }

    const char *req_exts[] = {
        VK_KHR_EXTERNAL_MEMORY_EXTENSION_NAME,
        VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME,
        VK_KHR_EXTERNAL_SEMAPHORE_EXTENSION_NAME,
        VK_KHR_EXTERNAL_SEMAPHORE_FD_EXTENSION_NAME,
        VK_ANDROID_EXTERNAL_MEMORY_ANDROID_HARDWARE_BUFFER_EXTENSION_NAME
    };
    const char *enabled_exts[8];
    uint32_t enabled_count = 0;
    for (size_t i = 0; i < sizeof(req_exts) / sizeof(req_exts[0]); i++) {
        enabled_exts[enabled_count++] = req_exts[i];
    }
    bridge->has_dmabuf_ext = false;
    for (uint32_t j = 0; j < ext_count && avail_exts; j++) {
        if (strcmp(avail_exts[j].extensionName, VK_EXT_EXTERNAL_MEMORY_DMA_BUF_EXTENSION_NAME) == 0) {
            bridge->has_dmabuf_ext = true;
            enabled_exts[enabled_count++] = VK_EXT_EXTERNAL_MEMORY_DMA_BUF_EXTENSION_NAME;
            break;
        }
    }
    free(avail_exts);

    VkDeviceCreateInfo dci = {
        .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
        .queueCreateInfoCount = 1,
        .pQueueCreateInfos = &qci,
        .enabledExtensionCount = enabled_count,
        .ppEnabledExtensionNames = enabled_exts
    };
    if (vkCreateDevice(bridge->phys_dev, &dci, NULL, &bridge->device) != VK_SUCCESS) {
        fprintf(stderr, "[termux-waycompd] vkCreateDevice failed (dmabuf_ext=%d).\n",
                bridge->has_dmabuf_ext ? 1 : 0);
        vkDestroyInstance(bridge->instance, NULL);
        waycomp_ahb_pool_destroy(&bridge->pool);
        pthread_mutex_destroy(&bridge->send_lock);
        return -EIO;
    }
    vkGetDeviceQueue(bridge->device, bridge->queue_family, 0, &bridge->queue);

    VkCommandPoolCreateInfo cpci = {
        .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
        .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
        .queueFamilyIndex = bridge->queue_family
    };
    if (vkCreateCommandPool(bridge->device, &cpci, NULL, &bridge->cmd_pool) != VK_SUCCESS) {
        vkDestroyDevice(bridge->device, NULL);
        vkDestroyInstance(bridge->instance, NULL);
        waycomp_ahb_pool_destroy(&bridge->pool);
        pthread_mutex_destroy(&bridge->send_lock);
        return -EIO;
    }

    bridge->pfn_get_ahb_props = (PFN_vkGetAndroidHardwareBufferPropertiesANDROID)
        vkGetDeviceProcAddr(bridge->device, "vkGetAndroidHardwareBufferPropertiesANDROID");
    bridge->pfn_get_sem_fd = (PFN_vkGetSemaphoreFdKHR)
        vkGetDeviceProcAddr(bridge->device, "vkGetSemaphoreFdKHR");
    bridge->pfn_import_sem_fd = (PFN_vkImportSemaphoreFdKHR)
        vkGetDeviceProcAddr(bridge->device, "vkImportSemaphoreFdKHR");
    bridge->initialized = true;
    return 0;
#else
    waycomp_diag_set_backend(diag, WAYCOMP_BACKEND_DMABUF_VK_AHB, bridge->caps.gpu_driver_name);
    bridge->initialized = true;
    return 0;
#endif
}

void waycomp_vk_bridge_destroy(waycomp_vk_bridge_t *bridge) {
    if (!bridge) return;
#ifdef __ANDROID__
    if (bridge->device != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(bridge->device);
        for (int i = 0; i < WAYCOMP_AHB_POOL_CAP; i++) {
            destroy_slot_all(bridge->device, bridge->cmd_pool, &bridge->vk_slots[i]);
        }
        if (bridge->cmd_pool != VK_NULL_HANDLE) {
            vkDestroyCommandPool(bridge->device, bridge->cmd_pool, NULL);
            bridge->cmd_pool = VK_NULL_HANDLE;
        }
        vkDestroyDevice(bridge->device, NULL);
        bridge->device = VK_NULL_HANDLE;
    }
    if (bridge->instance != VK_NULL_HANDLE) {
        vkDestroyInstance(bridge->instance, NULL);
        bridge->instance = VK_NULL_HANDLE;
    }
#endif
    waycomp_ahb_pool_destroy(&bridge->pool);
    if (bridge->initialized) {
        pthread_mutex_destroy(&bridge->send_lock);
        bridge->initialized = false;
    }
}

void waycomp_vk_bridge_set_ipc_fd(waycomp_vk_bridge_t *bridge, int android_ipc_fd) {
    if (!bridge || !bridge->initialized) return;
    pthread_mutex_lock(&bridge->send_lock);
    bridge->android_ipc_fd = android_ipc_fd;
    waycomp_ahb_pool_reset_registrations(&bridge->pool);
    pthread_mutex_unlock(&bridge->send_lock);
}

int waycomp_vk_bridge_send_packet(waycomp_vk_bridge_t *bridge,
                                  waycomp_msg_type_t type,
                                  const void *payload,
                                  uint32_t payload_size,
                                  const int *fds,
                                  size_t fd_count) {
    if (!bridge || !bridge->initialized) return -EINVAL;
    pthread_mutex_lock(&bridge->send_lock);
    if (bridge->android_ipc_fd < 0) {
        pthread_mutex_unlock(&bridge->send_lock);
        return -ENOTCONN;
    }
    waycomp_ipc_header_t hdr = {
        .magic = WAYCOMP_IPC_MAGIC,
        .version = WAYCOMP_IPC_VERSION,
        .type = (uint16_t)type,
        .payload_size = payload_size,
        .fd_count = (uint32_t)fd_count,
        .seq = bridge->next_seq++
    };
    int rc = waycomp_ipc_send_msg(bridge->android_ipc_fd, &hdr, payload, fds, fd_count);
    pthread_mutex_unlock(&bridge->send_lock);
    return rc;
}

int waycomp_vk_bridge_release_buffer(waycomp_vk_bridge_t *bridge,
                                     uint64_t buffer_id,
                                     int release_fence_fd) {
    if (!bridge || !bridge->initialized) {
        if (release_fence_fd >= 0) close(release_fence_fd);
        return -EINVAL;
    }
    return waycomp_ahb_pool_release(&bridge->pool, buffer_id, release_fence_fd);
}

int waycomp_vk_bridge_submit_dmabuf(waycomp_vk_bridge_t *bridge,
                                     const waycomp_dmabuf_params_t *params,
                                     int acquire_fence_fd,
                                     const waycomp_damage_ring_t *damage) {
    if (!bridge || !bridge->initialized || !params) {
        if (acquire_fence_fd >= 0) close(acquire_fence_fd);
        return -EINVAL;
    }

    int val_rc = waycomp_dmabuf_validate_params(&bridge->caps, params);
    if (val_rc != 0) {
        if (acquire_fence_fd >= 0) close(acquire_fence_fd);
        waycomp_diag_record_import_failure(bridge->diag, val_rc);
        return val_rc;
    }

    uint64_t buffer_id = 0;
    int slot = waycomp_ahb_pool_acquire(
        &bridge->pool, params->width, params->height, params->drm_fourcc, &buffer_id);
    if (slot < 0) {
        if (acquire_fence_fd >= 0) close(acquire_fence_fd);
        waycomp_diag_record_import_failure(bridge->diag, slot);
        return slot;
    }

    int out_fence = acquire_fence_fd;
    bool own_out_fence = false;

#ifdef __ANDROID__
    if (bridge->device != VK_NULL_HANDLE) {
        int slot_rc = ensure_slot_ahb_and_vk(
            bridge, slot, params->width, params->height, params->drm_fourcc, false);
        if (slot_rc != 0) {
            if (acquire_fence_fd >= 0) close(acquire_fence_fd);
            waycomp_ahb_pool_release(&bridge->pool, buffer_id, -1);
            waycomp_diag_record_import_failure(bridge->diag, slot_rc);
            return slot_rc;
        }
        int vk_out_fence = -1;
        int blit_rc = gpu_blit_dmabuf_to_slot(
            bridge, slot, params, acquire_fence_fd, damage, &vk_out_fence);
        if (blit_rc != 0) {
            if (acquire_fence_fd >= 0) close(acquire_fence_fd);
            waycomp_ahb_pool_release(&bridge->pool, buffer_id, -1);
            waycomp_diag_record_import_failure(bridge->diag, blit_rc);
            return blit_rc;
        }
        if (acquire_fence_fd >= 0) {
            close(acquire_fence_fd);
            acquire_fence_fd = -1;
        }
        out_fence = vk_out_fence;
        own_out_fence = (out_fence >= 0);
    }
#endif

    waycomp_msg_frame_commit_t commit;
    memset(&commit, 0, sizeof(commit));
    commit.buffer_id = buffer_id;
    commit.damage_count = damage ? waycomp_damage_export(damage, commit.damage, WAYCOMP_MAX_DAMAGE_RECTS) : 0;
    commit.has_acquire_fence = (out_fence >= 0) ? 1u : 0u;

    int rc = 0;
    pthread_mutex_lock(&bridge->send_lock);
    if (bridge->android_ipc_fd >= 0) {
#ifdef __ANDROID__
        if (!waycomp_ahb_pool_is_sent(&bridge->pool, slot, buffer_id) &&
            bridge->vk_slots[slot].ahb != NULL) {
            waycomp_msg_ahb_register_t reg = {
                .buffer_id = buffer_id,
                .width = params->width,
                .height = params->height,
                .stride = bridge->vk_slots[slot].stride,
                .ahb_format = bridge->vk_slots[slot].ahb_format,
                .drm_fourcc = params->drm_fourcc,
                .usage_flags = AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE |
                               AHARDWAREBUFFER_USAGE_GPU_FRAMEBUFFER |
                               AHARDWAREBUFFER_USAGE_COMPOSER_OVERLAY
            };
            waycomp_ipc_header_t reg_hdr = {
                .magic = WAYCOMP_IPC_MAGIC,
                .version = WAYCOMP_IPC_VERSION,
                .type = WAYCOMP_MSG_AHB_REGISTER,
                .payload_size = (uint32_t)sizeof(reg),
                .fd_count = 0,
                .seq = bridge->next_seq++
            };
            rc = waycomp_ipc_send_msg(bridge->android_ipc_fd, &reg_hdr, &reg, NULL, 0);
            if (rc == 0) {
                int ahb_rc = AHardwareBuffer_sendHandleToUnixSocket(
                    bridge->vk_slots[slot].ahb, bridge->android_ipc_fd);
                if (ahb_rc == 0) {
                    waycomp_ahb_pool_mark_sent(&bridge->pool, slot, buffer_id, true);
                } else {
                    rc = ahb_rc < 0 ? ahb_rc : -EIO;
                }
            }
        }
#endif
        if (rc == 0) {
            uint64_t seq = bridge->next_seq++;
            commit.frame_seq = seq;
            waycomp_ipc_header_t hdr = {
                .magic = WAYCOMP_IPC_MAGIC,
                .version = WAYCOMP_IPC_VERSION,
                .type = WAYCOMP_MSG_FRAME_COMMIT,
                .payload_size = (uint32_t)sizeof(commit),
                .fd_count = commit.has_acquire_fence,
                .seq = seq
            };
            rc = waycomp_ipc_send_msg(
                bridge->android_ipc_fd,
                &hdr,
                &commit,
                commit.has_acquire_fence ? &out_fence : NULL,
                commit.has_acquire_fence
            );
        }
    } else {
        /* Keep buffer_id sequence advancing in offline/headless mode */
        commit.frame_seq = bridge->next_seq++;
    }
    pthread_mutex_unlock(&bridge->send_lock);

    if (out_fence >= 0 && (own_out_fence || out_fence == acquire_fence_fd)) {
        close(out_fence);
        if (out_fence == acquire_fence_fd) acquire_fence_fd = -1;
    }
    if (acquire_fence_fd >= 0) {
        close(acquire_fence_fd);
    }

    if (rc == 0) {
        waycomp_diag_record_frame(bridge->diag, 0, 1, 16667, 4100, 0);
    } else {
        waycomp_ahb_pool_release(&bridge->pool, buffer_id, -1);
        waycomp_diag_record_import_failure(bridge->diag, rc);
    }
    return rc;
}

int waycomp_vk_bridge_submit_shm(waycomp_vk_bridge_t *bridge,
                                 const void *pixels,
                                 uint32_t width,
                                 uint32_t height,
                                 uint32_t stride,
                                 uint32_t drm_fourcc,
                                 const waycomp_damage_ring_t *damage) {
    if (!bridge || !bridge->initialized || !pixels || width == 0 || height == 0) {
        return -EINVAL;
    }
    if (!waycomp_drm_is_format_supported(&bridge->caps, drm_fourcc, WAYCOMP_DRM_FORMAT_MOD_LINEAR)) {
        return -ENOTSUP;
    }
    uint32_t bpp = (drm_fourcc == WAYCOMP_DRM_FORMAT_RGB565) ? 2u : 4u;
    if ((uint64_t)stride < (uint64_t)width * (uint64_t)bpp) {
        return -EINVAL;
    }

    uint64_t buffer_id = 0;
    int slot = waycomp_ahb_pool_acquire(&bridge->pool, width, height, drm_fourcc, &buffer_id);
    if (slot < 0) {
        waycomp_diag_record_import_failure(bridge->diag, slot);
        return slot;
    }

    int out_fence = -1;
#ifdef __ANDROID__
    if (bridge->device != VK_NULL_HANDLE) {
        int slot_rc = ensure_slot_ahb_and_vk(bridge, slot, width, height, drm_fourcc, true);
        if (slot_rc != 0) {
            waycomp_ahb_pool_release(&bridge->pool, buffer_id, -1);
            waycomp_diag_record_import_failure(bridge->diag, slot_rc);
            return slot_rc;
        }
        waycomp_vk_slot_res_t *res = &bridge->vk_slots[slot];
        void *dst_raw = NULL;
        if (AHardwareBuffer_lock(res->ahb, AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN, -1, NULL, &dst_raw) != 0 ||
            !dst_raw) {
            waycomp_ahb_pool_release(&bridge->pool, buffer_id, -1);
            waycomp_diag_record_import_failure(bridge->diag, -EIO);
            return -EIO;
        }
        const uint8_t *src_bytes = (const uint8_t *)pixels;
        uint8_t *dst_bytes = (uint8_t *)dst_raw;
        uint32_t dst_stride_bytes = res->stride * bpp;
        bool swizzle_bgra = (drm_fourcc == WAYCOMP_DRM_FORMAT_ARGB8888 ||
                             drm_fourcc == WAYCOMP_DRM_FORMAT_XRGB8888);
        bool force_opaque = (drm_fourcc == WAYCOMP_DRM_FORMAT_XRGB8888 ||
                             drm_fourcc == WAYCOMP_DRM_FORMAT_XBGR8888);
        for (uint32_t y = 0; y < height; y++) {
            const uint8_t *srow = src_bytes + (size_t)y * (size_t)stride;
            uint8_t *drow = dst_bytes + (size_t)y * (size_t)dst_stride_bytes;
            if (swizzle_bgra) {
                for (uint32_t x = 0; x < width; x++) {
                    drow[x * 4 + 0] = srow[x * 4 + 2];
                    drow[x * 4 + 1] = srow[x * 4 + 1];
                    drow[x * 4 + 2] = srow[x * 4 + 0];
                    drow[x * 4 + 3] = force_opaque ? 0xFFu : srow[x * 4 + 3];
                }
            } else {
                memcpy(drow, srow, (size_t)width * (size_t)bpp);
            }
        }
        AHardwareBuffer_unlock(res->ahb, &out_fence);
    }
#else
    (void)bpp;
#endif

    waycomp_msg_frame_commit_t commit;
    memset(&commit, 0, sizeof(commit));
    commit.buffer_id = buffer_id;
    commit.damage_count = damage ? waycomp_damage_export(damage, commit.damage, WAYCOMP_MAX_DAMAGE_RECTS) : 0;
    commit.has_acquire_fence = (out_fence >= 0) ? 1u : 0u;

    int rc = 0;
    pthread_mutex_lock(&bridge->send_lock);
    if (bridge->android_ipc_fd >= 0) {
#ifdef __ANDROID__
        if (!waycomp_ahb_pool_is_sent(&bridge->pool, slot, buffer_id) &&
            bridge->vk_slots[slot].ahb != NULL) {
            waycomp_msg_ahb_register_t reg = {
                .buffer_id = buffer_id,
                .width = width,
                .height = height,
                .stride = bridge->vk_slots[slot].stride,
                .ahb_format = bridge->vk_slots[slot].ahb_format,
                .drm_fourcc = drm_fourcc,
                .usage_flags = AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE |
                               AHARDWAREBUFFER_USAGE_GPU_FRAMEBUFFER |
                               AHARDWAREBUFFER_USAGE_COMPOSER_OVERLAY |
                               AHARDWAREBUFFER_USAGE_CPU_WRITE_OFTEN
            };
            waycomp_ipc_header_t reg_hdr = {
                .magic = WAYCOMP_IPC_MAGIC,
                .version = WAYCOMP_IPC_VERSION,
                .type = WAYCOMP_MSG_AHB_REGISTER,
                .payload_size = (uint32_t)sizeof(reg),
                .fd_count = 0,
                .seq = bridge->next_seq++
            };
            rc = waycomp_ipc_send_msg(bridge->android_ipc_fd, &reg_hdr, &reg, NULL, 0);
            if (rc == 0) {
                int ahb_rc = AHardwareBuffer_sendHandleToUnixSocket(
                    bridge->vk_slots[slot].ahb, bridge->android_ipc_fd);
                if (ahb_rc == 0) {
                    waycomp_ahb_pool_mark_sent(&bridge->pool, slot, buffer_id, true);
                } else {
                    rc = ahb_rc < 0 ? ahb_rc : -EIO;
                }
            }
        }
#endif
        if (rc == 0) {
            uint64_t seq = bridge->next_seq++;
            commit.frame_seq = seq;
            waycomp_ipc_header_t hdr = {
                .magic = WAYCOMP_IPC_MAGIC,
                .version = WAYCOMP_IPC_VERSION,
                .type = WAYCOMP_MSG_FRAME_COMMIT,
                .payload_size = (uint32_t)sizeof(commit),
                .fd_count = commit.has_acquire_fence,
                .seq = seq
            };
            rc = waycomp_ipc_send_msg(
                bridge->android_ipc_fd,
                &hdr,
                &commit,
                commit.has_acquire_fence ? &out_fence : NULL,
                commit.has_acquire_fence
            );
        }
    } else {
        commit.frame_seq = bridge->next_seq++;
    }
    pthread_mutex_unlock(&bridge->send_lock);

    if (out_fence >= 0) close(out_fence);

    if (rc == 0) {
        waycomp_diag_record_frame(bridge->diag, 1, 0, 16667, 4500, 0);
    } else {
        waycomp_ahb_pool_release(&bridge->pool, buffer_id, -1);
        waycomp_diag_record_import_failure(bridge->diag, rc);
    }
    return rc;
}
