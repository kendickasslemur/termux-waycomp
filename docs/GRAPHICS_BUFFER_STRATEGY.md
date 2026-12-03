# Graphics, Buffer-Sharing & Synchronization Strategy

## 1. Target Stack Analysis: Adreno 640 / Android 10 (API 29) / Turnip KGSL

### Verified Hardware & Kernel Constraints
- **GPU**: Qualcomm Adreno 640 (`SM8150`), Vulkan 1.3 via Mesa Turnip (`kgsl` winsys).
- **Restricted**: `/dev/dri/renderD128` and `/dev/dri/card0` are not available to unprivileged Termux processes.
- **Available**:
  - `/dev/kgsl-3d0` (Turnip Vulkan ICD inside Termux and `proot-distro`).
  - `AHardwareBuffer` (`<android/hardware_buffer.h>`, API 26+) and `AHardwareBuffer_sendHandleToUnixSocket` / `recvHandleFromUnixSocket`.
  - `ASurfaceControl` + `ASurfaceTransaction` (`<android/surface_control.h>`, API 29 / Android 10).
  - `VK_ANDROID_external_memory_android_hardware_buffer` + `VK_KHR_external_semaphore_fd` + `VK_EXT_external_memory_dma_buf`.

---

## 2. Three-Tier Buffer Sharing Pipeline (Zero CPU Copies by Default)

### Path A — Direct `AHardwareBuffer` GPU Path (Optimal Zero-Copy, `cpu_copies = 0, gpu_copies = 0`)
Used when the Termux client or `termux-waycompd` allocates rendering targets directly via `AHardwareBuffer_allocate()` (or Vulkan `VK_ANDROID_external_memory_android_hardware_buffer` exportable memory):
1. Buffer allocated with `AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM` (or `R8G8B8X8_UNORM`) and usage `AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE | AHARDWAREBUFFER_USAGE_GPU_COLOR_OUTPUT | AHARDWAREBUFFER_USAGE_COMPOSITOR_OVERLAY`.
2. Handle transmitted once at swapchain creation time via `AHardwareBuffer_sendHandleToUnixSocket(ahb, ipc_fd)` and cached by `buffer_id` in `Termux:Waycomp` APK.
3. Per-frame commit transmits only `(buffer_id, damage_rects[], acquire_fence_fd)` via `SCM_RIGHTS`.
4. Android APK calls `ASurfaceTransaction_setBuffer(tx, child_sc, cached_ahb, acquire_fence_fd)` + `ASurfaceTransaction_setDamageRegion(...)` + `ASurfaceTransaction_apply(tx)`.

### Path B — Turnip `dma-buf` Bridge Path (Default for `proot` Compositors, `cpu_copies = 0, gpu_copies = 1`)
Because Linux compositors inside `proot` (Sway, Labwc, Hyprland) use `zwp_linux_dmabuf_v1` with Turnip-exported `dma_buf` FDs (which on Kernel 4.14 KGSL do **not** embed Qualcomm gralloc mapper private handles required directly by SurfaceFlinger):
1. Nested compositor renders frame on Adreno 640 via Turnip (Vulkan) or Zink+Turnip (GLES2) and submits `zwp_linux_dmabuf_v1` (`dma_buf` FD + format + modifier + stride + optional `acquire_fence` FD) to `termux-waycompd` over `wayland-host-0`.
2. `termux-waycompd` (running in native Termux NDK ABI) imports the `dma_buf` FD into Vulkan using `VK_EXT_external_memory_dma_buf` (importing once and caching by inode/buffer ID when reused across swapchain slots).
3. `termux-waycompd` performs a **GPU-side `vkCmdBlitImage` / `vkCmdCopyImage`** (with damage-rect scissor regions) into a pre-allocated, SurfaceFlinger-blessed **`AHardwareBuffer`** backed by `VK_ANDROID_external_memory_android_hardware_buffer`.
4. Vulkan submits the command buffer signaling a `VK_KHR_external_semaphore_fd` (`SYNC_FD`) fence (`vkGetSemaphoreFdKHR`), and sends `(ahb_slot_id, acquire_fence_fd)` to `Termux:Waycomp` APK.
5. `Termux:Waycomp` passes the `AHardwareBuffer` + `acquire_fence_fd` directly into `ASurfaceTransaction_setBuffer()`. **Zero CPU pixel copies occur anywhere in this pipeline.**

### Path C — Explicit Fallback Path (`wl_shm` / `memfd` Staging, `cpu_copies = 0 or 1, gpu_copies = 1`)
- **Never silent**: Only used when a client explicitly submits `wl_shm` (e.g., cursor surfaces, software toolkits) OR when `WAYCOMP_ALLOW_SHM_FALLBACK=1` is configured after a logged `dma-buf` import failure.
- **Never silently falls back to `llvmpipe`**: If Turnip `/dev/kgsl-3d0` fails to initialize, `termux-waycompd` reports a structured error (`ERR_NO_HARDWARE_GPU`) unless `WAYCOMP_ALLOW_SW_RENDER=1` is explicitly passed.

---

## 3. Synchronization & Frame Pacing

1. **Acquire Synchronization**:
   - Compositor -> `termux-waycompd`: `zwp_linux_explicit_synchronization_v1` (`acquire_fence`) or `linux-drm-syncobj-v1` (converted to `SYNC_FD`).
   - `termux-waycompd` -> `Termux:Waycomp` APK: `acquire_fence_fd` passed via `SCM_RIGHTS` directly into `ASurfaceTransaction_setBuffer`. SurfaceFlinger/HWC2 waits on the GPU fence in hardware without stalling the CPU.
2. **Release Synchronization**:
   - `ASurfaceTransaction_setOnComplete` (and `ASurfaceTransaction_setBuffer` `releaseFenceFd` via `ASurfaceTransactionStats_getPreviousReleaseFenceFd` on API 29+) returns the previous buffer's release fence FD to the APK, which forwards `(ahb_slot_id, release_fence_fd)` back to `termux-waycompd` to signal `zwp_linux_buffer_release_v1` / `wl_buffer.release`.
3. **Frame Pacing & Damage Tracking**:
   - `wl_surface.frame` callbacks are driven by Android `Choreographer.FrameCallback` ticks forwarded over the IPC channel (never an unthrottled `while(1)` loop).
   - Partial damage (`wl_surface.damage_buffer`) is tracked per surface in a bounded damage ring (`max_rects = 16`, coalescing on overflow) and forwarded to `ASurfaceTransaction_setBufferTransparency` / `ASurfaceTransaction_setGeometry` / dirty rect hints.

---

## 4. Mandatory Diagnostic Counters

Every running session exposes live atomic counters via `termux-waycomp status` and IPC telemetry:
- `cpu_copies_per_frame` (must equal `0` on Path A/B)
- `gpu_copies_per_frame` (`0` on Path A, `1` on Path B)
- `dmabuf_import_failures` (counter + last `errno`/`VkResult`)
- `ahb_alloc_failures`
- `presentation_latency_us` (commit timestamp -> `ASurfaceTransaction` onComplete timestamp)
- `frame_time_us` (EMA + p95 frame interval)
- `dropped_frames`
- `active_backend` (`AHB_DIRECT` | `DMABUF_VK_BLIT_AHB` | `SHM_VK_STAGING`)
- `active_gpu_name` (e.g., `Turnip Adreno (TM) 640`)
- `resident_buffer_bytes` (live sum of pooled `AHardwareBuffer` + Vulkan staging allocations)
