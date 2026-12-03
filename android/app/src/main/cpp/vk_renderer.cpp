#include <android/hardware_buffer.h>
#include <android/log.h>
#include <android/native_window.h>
#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <fcntl.h>
#include <limits>
#include <mutex>
#include <unistd.h>
#include <vector>
#include <vulkan/vulkan.h>
#include <vulkan/vulkan_android.h>

#define LOG_TAG "WaycompVkFallback"
#define ALOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define ALOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

/*
 * vk_renderer.cpp
 *
 * Secondary Vulkan ANativeWindow swapchain presenter used when ASurfaceControl
 * is disabled by configuration or unavailable. Imports incoming AHardwareBuffers
 * via VK_ANDROID_external_memory_android_hardware_buffer and blits them into
 * the Android VkSwapchainKHR. Never silently uses CPU/llvmpipe devices.
 */

class VkWindowPresenter {
public:
    bool init(ANativeWindow *window) {
        std::lock_guard<std::mutex> lock(mu_);
        if (!window) return false;
        releaseLocked();
        window_ = window;
        ANativeWindow_acquire(window_);

        VkApplicationInfo app{};
        app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
        app.pApplicationName = "Termux:Waycomp";
        app.applicationVersion = VK_MAKE_VERSION(0, 1, 0);
        app.apiVersion = VK_API_VERSION_1_1;

        const char *exts[] = {
            VK_KHR_SURFACE_EXTENSION_NAME,
            VK_KHR_ANDROID_SURFACE_EXTENSION_NAME,
            VK_KHR_EXTERNAL_MEMORY_CAPABILITIES_EXTENSION_NAME,
            VK_KHR_EXTERNAL_SEMAPHORE_CAPABILITIES_EXTENSION_NAME
        };

        VkInstanceCreateInfo ici{};
        ici.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
        ici.pApplicationInfo = &app;
        ici.enabledExtensionCount = 4;
        ici.ppEnabledExtensionNames = exts;

        if (vkCreateInstance(&ici, nullptr, &instance_) != VK_SUCCESS) {
            ALOGE("vkCreateInstance failed");
            releaseLocked();
            return false;
        }

        VkAndroidSurfaceCreateInfoKHR sci{};
        sci.sType = VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR;
        sci.window = window_;
        if (vkCreateAndroidSurfaceKHR(instance_, &sci, nullptr, &surface_) != VK_SUCCESS) {
            ALOGE("vkCreateAndroidSurfaceKHR failed");
            releaseLocked();
            return false;
        }

        uint32_t gpu_count = 0;
        vkEnumeratePhysicalDevices(instance_, &gpu_count, nullptr);
        if (gpu_count == 0) {
            releaseLocked();
            return false;
        }
        if (gpu_count > 8) gpu_count = 8;
        VkPhysicalDevice gpus[8]{};
        vkEnumeratePhysicalDevices(instance_, &gpu_count, gpus);

        for (uint32_t i = 0; i < gpu_count; i++) {
            VkPhysicalDeviceProperties props{};
            vkGetPhysicalDeviceProperties(gpus[i], &props);
            if (props.deviceType != VK_PHYSICAL_DEVICE_TYPE_CPU) {
                uint32_t qf_count = 0;
                vkGetPhysicalDeviceQueueFamilyProperties(gpus[i], &qf_count, nullptr);
                std::vector<VkQueueFamilyProperties> qfs(qf_count);
                vkGetPhysicalDeviceQueueFamilyProperties(gpus[i], &qf_count, qfs.data());
                for (uint32_t q = 0; q < qf_count; q++) {
                    VkBool32 present_ok = VK_FALSE;
                    vkGetPhysicalDeviceSurfaceSupportKHR(gpus[i], q, surface_, &present_ok);
                    if ((qfs[q].queueFlags & VK_QUEUE_GRAPHICS_BIT) && present_ok == VK_TRUE) {
                        phys_dev_ = gpus[i];
                        queue_family_ = q;
                        ALOGI("Selected Vulkan hardware GPU: %s (qf=%u)", props.deviceName, q);
                        break;
                    }
                }
                if (phys_dev_ != VK_NULL_HANDLE) break;
            }
        }
        if (phys_dev_ == VK_NULL_HANDLE) {
            ALOGE("No non-CPU Vulkan device with present support found");
            releaseLocked();
            return false;
        }
        vkGetPhysicalDeviceMemoryProperties(phys_dev_, &mem_props_);

        float prio = 1.0f;
        VkDeviceQueueCreateInfo qci{};
        qci.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
        qci.queueFamilyIndex = queue_family_;
        qci.queueCount = 1;
        qci.pQueuePriorities = &prio;

        const char *dev_exts[] = {
            VK_KHR_SWAPCHAIN_EXTENSION_NAME,
            VK_KHR_EXTERNAL_MEMORY_EXTENSION_NAME,
            VK_KHR_EXTERNAL_SEMAPHORE_EXTENSION_NAME,
            VK_KHR_EXTERNAL_SEMAPHORE_FD_EXTENSION_NAME,
            VK_ANDROID_EXTERNAL_MEMORY_ANDROID_HARDWARE_BUFFER_EXTENSION_NAME
        };
        VkDeviceCreateInfo dci{};
        dci.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
        dci.queueCreateInfoCount = 1;
        dci.pQueueCreateInfos = &qci;
        dci.enabledExtensionCount = 5;
        dci.ppEnabledExtensionNames = dev_exts;

        if (vkCreateDevice(phys_dev_, &dci, nullptr, &device_) != VK_SUCCESS) {
            ALOGE("vkCreateDevice failed");
            releaseLocked();
            return false;
        }
        vkGetDeviceQueue(device_, queue_family_, 0, &queue_);

        pfn_get_ahb_props_ = reinterpret_cast<PFN_vkGetAndroidHardwareBufferPropertiesANDROID>(
            vkGetDeviceProcAddr(device_, "vkGetAndroidHardwareBufferPropertiesANDROID"));
        pfn_import_sem_fd_ = reinterpret_cast<PFN_vkImportSemaphoreFdKHR>(
            vkGetDeviceProcAddr(device_, "vkImportSemaphoreFdKHR"));

        VkCommandPoolCreateInfo cpci{};
        cpci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        cpci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        cpci.queueFamilyIndex = queue_family_;
        if (vkCreateCommandPool(device_, &cpci, nullptr, &cmd_pool_) != VK_SUCCESS) {
            releaseLocked();
            return false;
        }

        VkCommandBufferAllocateInfo cbai{};
        cbai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        cbai.commandPool = cmd_pool_;
        cbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cbai.commandBufferCount = 1;
        if (vkAllocateCommandBuffers(device_, &cbai, &cmd_) != VK_SUCCESS) {
            releaseLocked();
            return false;
        }

        VkSemaphoreCreateInfo sci_sem{};
        sci_sem.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
        if (vkCreateSemaphore(device_, &sci_sem, nullptr, &img_avail_sem_) != VK_SUCCESS ||
            vkCreateSemaphore(device_, &sci_sem, nullptr, &render_done_sem_) != VK_SUCCESS) {
            releaseLocked();
            return false;
        }

        VkFenceCreateInfo fci{};
        fci.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        if (vkCreateFence(device_, &fci, nullptr, &submit_fence_) != VK_SUCCESS) {
            releaseLocked();
            return false;
        }

        if (!recreateSwapchainLocked()) {
            releaseLocked();
            return false;
        }
        return true;
    }

    int presentAhb(AHardwareBuffer *ahb, uint32_t width, uint32_t height, int acquire_fence_fd) {
        std::lock_guard<std::mutex> lock(mu_);
        if (!device_ || !swapchain_ || !ahb || width == 0 || height == 0) {
            if (acquire_fence_fd >= 0) close(acquire_fence_fd);
            return -ENODEV;
        }

        VkAndroidHardwareBufferPropertiesANDROID ahb_props{};
        ahb_props.sType = VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_PROPERTIES_ANDROID;
        if (!pfn_get_ahb_props_ ||
            pfn_get_ahb_props_(device_, ahb, &ahb_props) != VK_SUCCESS) {
            if (acquire_fence_fd >= 0) close(acquire_fence_fd);
            return -EIO;
        }

        uint32_t mem_idx = findMemoryType(ahb_props.memoryTypeBits);
        if (mem_idx == UINT32_MAX) {
            if (acquire_fence_fd >= 0) close(acquire_fence_fd);
            return -ENOTSUP;
        }

        VkExternalMemoryImageCreateInfo ext_ici{};
        ext_ici.sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO;
        ext_ici.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_ANDROID_HARDWARE_BUFFER_BIT_ANDROID;

        VkImageCreateInfo ici{};
        ici.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        ici.pNext = &ext_ici;
        ici.imageType = VK_IMAGE_TYPE_2D;
        ici.format = VK_FORMAT_R8G8B8A8_UNORM;
        ici.extent = { width, height, 1 };
        ici.mipLevels = 1;
        ici.arrayLayers = 1;
        ici.samples = VK_SAMPLE_COUNT_1_BIT;
        ici.tiling = VK_IMAGE_TILING_OPTIMAL;
        ici.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        ici.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

        VkImage src_img = VK_NULL_HANDLE;
        VkDeviceMemory src_mem = VK_NULL_HANDLE;
        if (vkCreateImage(device_, &ici, nullptr, &src_img) != VK_SUCCESS) {
            if (acquire_fence_fd >= 0) close(acquire_fence_fd);
            return -EIO;
        }

        VkImportAndroidHardwareBufferInfoANDROID import_ahb{};
        import_ahb.sType = VK_STRUCTURE_TYPE_IMPORT_ANDROID_HARDWARE_BUFFER_INFO_ANDROID;
        import_ahb.buffer = ahb;
        VkMemoryDedicatedAllocateInfo ded{};
        ded.sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO;
        ded.pNext = &import_ahb;
        ded.image = src_img;
        VkMemoryAllocateInfo mai{};
        mai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        mai.pNext = &ded;
        mai.allocationSize = ahb_props.allocationSize;
        mai.memoryTypeIndex = mem_idx;

        if (vkAllocateMemory(device_, &mai, nullptr, &src_mem) != VK_SUCCESS ||
            vkBindImageMemory(device_, src_img, src_mem, 0) != VK_SUCCESS) {
            if (src_mem != VK_NULL_HANDLE) vkFreeMemory(device_, src_mem, nullptr);
            vkDestroyImage(device_, src_img, nullptr);
            if (acquire_fence_fd >= 0) close(acquire_fence_fd);
            return -EIO;
        }

        uint32_t img_idx = 0;
        VkResult acq_rc = vkAcquireNextImageKHR(
            device_, swapchain_, 1000000000ULL, img_avail_sem_, VK_NULL_HANDLE, &img_idx);
        if (acq_rc == VK_ERROR_OUT_OF_DATE_KHR) {
            if (!recreateSwapchainLocked()) {
                vkFreeMemory(device_, src_mem, nullptr);
                vkDestroyImage(device_, src_img, nullptr);
                if (acquire_fence_fd >= 0) close(acquire_fence_fd);
                return -EIO;
            }
            acq_rc = vkAcquireNextImageKHR(
                device_, swapchain_, 1000000000ULL, img_avail_sem_, VK_NULL_HANDLE, &img_idx);
        }
        if (acq_rc != VK_SUCCESS && acq_rc != VK_SUBOPTIMAL_KHR) {
            vkFreeMemory(device_, src_mem, nullptr);
            vkDestroyImage(device_, src_img, nullptr);
            if (acquire_fence_fd >= 0) close(acquire_fence_fd);
            return -EIO;
        }

        VkSemaphore ext_wait_sem = VK_NULL_HANDLE;
        if (acquire_fence_fd >= 0 && pfn_import_sem_fd_) {
            VkSemaphoreCreateInfo wsci{};
            wsci.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
            if (vkCreateSemaphore(device_, &wsci, nullptr, &ext_wait_sem) == VK_SUCCESS) {
                VkImportSemaphoreFdInfoKHR isfi{};
                isfi.sType = VK_STRUCTURE_TYPE_IMPORT_SEMAPHORE_FD_INFO_KHR;
                isfi.semaphore = ext_wait_sem;
                isfi.flags = VK_SEMAPHORE_IMPORT_TEMPORARY_BIT;
                isfi.handleType = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_SYNC_FD_BIT;
                isfi.fd = acquire_fence_fd;
                if (pfn_import_sem_fd_(device_, &isfi) == VK_SUCCESS) {
                    acquire_fence_fd = -1;
                } else {
                    vkDestroySemaphore(device_, ext_wait_sem, nullptr);
                    ext_wait_sem = VK_NULL_HANDLE;
                }
            }
        }
        if (acquire_fence_fd >= 0) {
            close(acquire_fence_fd);
            acquire_fence_fd = -1;
        }

        vkResetCommandBuffer(cmd_, 0);
        VkCommandBufferBeginInfo cbi{};
        cbi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        cbi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vkBeginCommandBuffer(cmd_, &cbi);

        VkImage dst_img = swapchain_images_[img_idx];
        VkImageMemoryBarrier pre[2]{};
        pre[0].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        pre[0].dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
        pre[0].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        pre[0].newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        pre[0].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        pre[0].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        pre[0].image = src_img;
        pre[0].subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };

        pre[1].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        pre[1].dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        pre[1].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        pre[1].newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        pre[1].srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        pre[1].dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        pre[1].image = dst_img;
        pre[1].subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };

        vkCmdPipelineBarrier(
            cmd_, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
            0, 0, nullptr, 0, nullptr, 2, pre);

        VkImageBlit blit{};
        blit.srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
        blit.srcOffsets[1] = { static_cast<int32_t>(width), static_cast<int32_t>(height), 1 };
        blit.dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
        blit.dstOffsets[1] = {
            static_cast<int32_t>(swap_extent_.width),
            static_cast<int32_t>(swap_extent_.height),
            1
        };
        vkCmdBlitImage(
            cmd_, src_img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
            dst_img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            1, &blit, VK_FILTER_LINEAR);

        VkImageMemoryBarrier post{};
        post.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        post.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        post.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        post.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
        post.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        post.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
        post.image = dst_img;
        post.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        vkCmdPipelineBarrier(
            cmd_, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
            0, 0, nullptr, 0, nullptr, 1, &post);
        vkEndCommandBuffer(cmd_);

        VkSemaphore wait_sems[2] = { img_avail_sem_, ext_wait_sem };
        VkPipelineStageFlags wait_stages[2] = {
            VK_PIPELINE_STAGE_TRANSFER_BIT,
            VK_PIPELINE_STAGE_TRANSFER_BIT
        };
        uint32_t wait_count = (ext_wait_sem != VK_NULL_HANDLE) ? 2u : 1u;

        vkResetFences(device_, 1, &submit_fence_);
        VkSubmitInfo si{};
        si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        si.waitSemaphoreCount = wait_count;
        si.pWaitSemaphores = wait_sems;
        si.pWaitDstStageMask = wait_stages;
        si.commandBufferCount = 1;
        si.pCommandBuffers = &cmd_;
        si.signalSemaphoreCount = 1;
        si.pSignalSemaphores = &render_done_sem_;

        VkResult sub_rc = vkQueueSubmit(queue_, 1, &si, submit_fence_);
        if (sub_rc == VK_SUCCESS) {
            VkPresentInfoKHR pi{};
            pi.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
            pi.waitSemaphoreCount = 1;
            pi.pWaitSemaphores = &render_done_sem_;
            pi.swapchainCount = 1;
            pi.pSwapchains = &swapchain_;
            pi.pImageIndices = &img_idx;
            VkResult pres_rc = vkQueuePresentKHR(queue_, &pi);
            if (pres_rc == VK_ERROR_OUT_OF_DATE_KHR) {
                recreateSwapchainLocked();
            }
            vkWaitForFences(device_, 1, &submit_fence_, VK_TRUE, 2000000000ULL);
        }

        if (ext_wait_sem != VK_NULL_HANDLE) {
            vkDestroySemaphore(device_, ext_wait_sem, nullptr);
        }
        vkFreeMemory(device_, src_mem, nullptr);
        vkDestroyImage(device_, src_img, nullptr);
        return (sub_rc == VK_SUCCESS) ? 0 : -EIO;
    }

    void release() {
        std::lock_guard<std::mutex> lock(mu_);
        releaseLocked();
    }

    ~VkWindowPresenter() { release(); }

private:
    uint32_t findMemoryType(uint32_t type_bits) const {
        for (uint32_t i = 0; i < mem_props_.memoryTypeCount; i++) {
            if (type_bits & (1u << i)) return i;
        }
        return std::numeric_limits<uint32_t>::max();
    }

    bool recreateSwapchainLocked() {
        if (!device_ || !phys_dev_ || !surface_ || !window_) return false;
        vkDeviceWaitIdle(device_);
        if (swapchain_ != VK_NULL_HANDLE) {
            vkDestroySwapchainKHR(device_, swapchain_, nullptr);
            swapchain_ = VK_NULL_HANDLE;
            swapchain_images_.clear();
        }

        VkSurfaceCapabilitiesKHR caps{};
        if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(phys_dev_, surface_, &caps) != VK_SUCCESS) {
            return false;
        }

        uint32_t win_w = static_cast<uint32_t>(std::max(1, ANativeWindow_getWidth(window_)));
        uint32_t win_h = static_cast<uint32_t>(std::max(1, ANativeWindow_getHeight(window_)));
        if (caps.currentExtent.width != UINT32_MAX) {
            swap_extent_ = caps.currentExtent;
        } else {
            swap_extent_.width = std::clamp(win_w, caps.minImageExtent.width, caps.maxImageExtent.width);
            swap_extent_.height = std::clamp(win_h, caps.minImageExtent.height, caps.maxImageExtent.height);
        }

        uint32_t min_imgs = std::max(caps.minImageCount, 3u);
        if (caps.maxImageCount > 0 && min_imgs > caps.maxImageCount) {
            min_imgs = caps.maxImageCount;
        }

        VkCompositeAlphaFlagBitsKHR alpha = VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
        if (!(caps.supportedCompositeAlpha & alpha)) {
            alpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
        }

        uint32_t fmt_count = 0;
        vkGetPhysicalDeviceSurfaceFormatsKHR(phys_dev_, surface_, &fmt_count, nullptr);
        VkSurfaceFormatKHR chosen_fmt{ VK_FORMAT_R8G8B8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR };
        if (fmt_count > 0) {
            std::vector<VkSurfaceFormatKHR> fmts(fmt_count);
            vkGetPhysicalDeviceSurfaceFormatsKHR(phys_dev_, surface_, &fmt_count, fmts.data());
            chosen_fmt = fmts[0];
            for (const auto &sf : fmts) {
                if (sf.format == VK_FORMAT_R8G8B8A8_UNORM &&
                    sf.colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
                    chosen_fmt = sf;
                    break;
                }
            }
        }

        VkSwapchainCreateInfoKHR sc_ci{};
        sc_ci.sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
        sc_ci.surface = surface_;
        sc_ci.minImageCount = min_imgs;
        sc_ci.imageFormat = chosen_fmt.format;
        sc_ci.imageColorSpace = chosen_fmt.colorSpace;
        sc_ci.imageExtent = swap_extent_;
        sc_ci.imageArrayLayers = 1;
        sc_ci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
        sc_ci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
        sc_ci.preTransform = caps.currentTransform;
        sc_ci.compositeAlpha = alpha;
        sc_ci.presentMode = VK_PRESENT_MODE_FIFO_KHR;
        sc_ci.clipped = VK_TRUE;

        if (vkCreateSwapchainKHR(device_, &sc_ci, nullptr, &swapchain_) != VK_SUCCESS) {
            ALOGE("vkCreateSwapchainKHR failed");
            return false;
        }

        uint32_t sc_count = 0;
        vkGetSwapchainImagesKHR(device_, swapchain_, &sc_count, nullptr);
        swapchain_images_.resize(sc_count);
        vkGetSwapchainImagesKHR(device_, swapchain_, &sc_count, swapchain_images_.data());
        return true;
    }

    void releaseLocked() {
        if (device_ != VK_NULL_HANDLE) {
            vkDeviceWaitIdle(device_);
            if (swapchain_ != VK_NULL_HANDLE) {
                vkDestroySwapchainKHR(device_, swapchain_, nullptr);
                swapchain_ = VK_NULL_HANDLE;
            }
            swapchain_images_.clear();
            if (submit_fence_ != VK_NULL_HANDLE) {
                vkDestroyFence(device_, submit_fence_, nullptr);
                submit_fence_ = VK_NULL_HANDLE;
            }
            if (img_avail_sem_ != VK_NULL_HANDLE) {
                vkDestroySemaphore(device_, img_avail_sem_, nullptr);
                img_avail_sem_ = VK_NULL_HANDLE;
            }
            if (render_done_sem_ != VK_NULL_HANDLE) {
                vkDestroySemaphore(device_, render_done_sem_, nullptr);
                render_done_sem_ = VK_NULL_HANDLE;
            }
            if (cmd_pool_ != VK_NULL_HANDLE) {
                vkDestroyCommandPool(device_, cmd_pool_, nullptr);
                cmd_pool_ = VK_NULL_HANDLE;
                cmd_ = VK_NULL_HANDLE;
            }
            vkDestroyDevice(device_, nullptr);
            device_ = VK_NULL_HANDLE;
        }
        if (surface_ != VK_NULL_HANDLE && instance_ != VK_NULL_HANDLE) {
            vkDestroySurfaceKHR(instance_, surface_, nullptr);
            surface_ = VK_NULL_HANDLE;
        }
        if (instance_ != VK_NULL_HANDLE) {
            vkDestroyInstance(instance_, nullptr);
            instance_ = VK_NULL_HANDLE;
        }
        phys_dev_ = VK_NULL_HANDLE;
        if (window_) {
            ANativeWindow_release(window_);
            window_ = nullptr;
        }
    }

    std::mutex mu_;
    ANativeWindow *window_ = nullptr;
    VkInstance instance_ = VK_NULL_HANDLE;
    VkSurfaceKHR surface_ = VK_NULL_HANDLE;
    VkPhysicalDevice phys_dev_ = VK_NULL_HANDLE;
    VkPhysicalDeviceMemoryProperties mem_props_{};
    uint32_t queue_family_ = 0;
    VkDevice device_ = VK_NULL_HANDLE;
    VkQueue queue_ = VK_NULL_HANDLE;
    VkCommandPool cmd_pool_ = VK_NULL_HANDLE;
    VkCommandBuffer cmd_ = VK_NULL_HANDLE;
    VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
    VkExtent2D swap_extent_{};
    std::vector<VkImage> swapchain_images_;
    VkSemaphore img_avail_sem_ = VK_NULL_HANDLE;
    VkSemaphore render_done_sem_ = VK_NULL_HANDLE;
    VkFence submit_fence_ = VK_NULL_HANDLE;
    PFN_vkGetAndroidHardwareBufferPropertiesANDROID pfn_get_ahb_props_ = nullptr;
    PFN_vkImportSemaphoreFdKHR pfn_import_sem_fd_ = nullptr;
};

static VkWindowPresenter g_vk_fallback;

bool waycomp_vk_fallback_init(ANativeWindow *window) {
    return g_vk_fallback.init(window);
}

int waycomp_vk_fallback_present(AHardwareBuffer *ahb, uint32_t width, uint32_t height, int acquire_fence_fd) {
    return g_vk_fallback.presentAhb(ahb, width, height, acquire_fence_fd);
}

void waycomp_vk_fallback_release() {
    g_vk_fallback.release();
}
