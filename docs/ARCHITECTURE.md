# termux-waycomp — Principal Systems Architecture & Feasibility Specification

## 1. Feasibility Assessment (Target Reference: Redmi K20 Pro / SM8150 / Adreno 640 / Android 10 / Non-Root)

### 1.1 Hardware & Kernel Reality
- **SoC / GPU**: Qualcomm Snapdragon 855 (`SM8150`), Adreno 640 (`aarch64`).
- **OS / Kernel**: Android 10 (API Level 29), MIUI 12.0.6, Linux Kernel 4.14, ~8 GB RAM, **no root**, **no KVM**.
- **Graphics Kernel Interface**: Qualcomm downstream **KGSL** (`/dev/kgsl-3d0`) is accessible to unprivileged Termux processes. Upstream Linux DRM/KMS nodes (`/dev/dri/card0`, `/dev/dri/renderD128`) are either absent or blocked by SELinux/permissions.
- **Userspace Vulkan Stack**: Mesa **Turnip** (`freedreno/turnip` with `kgsl` winsys) runs inside Termux and Arch Linux ARM `proot-distro`, exposing Vulkan 1.3 on Adreno 640.

### 1.2 What Is Possible vs. What Is Impossible Without Root

| Capability | Status Without Root | Technical Reason | Architectural Response |
| :--- | :--- | :--- | :--- |
| Adreno 640 Hardware Rendering (Vulkan / OpenGL via Zink) | **Possible** | `/dev/kgsl-3d0` is accessible; Mesa Turnip KGSL backend compiles cleanly for `aarch64`. | Use Turnip (Vulkan 1.3) + Zink (GL-on-Vulkan) inside `proot`. |
| Native Android Surface Presentation (`ASurfaceControl` / Vulkan WSI) | **Possible** | Android 10 (API 29) introduced NDK `ASurfaceControl` + `ASurfaceTransaction` alongside `SurfaceView.getSurfaceControl()`. | Present frames atomically via `ASurfaceTransaction_setBuffer` + sync fence FD, or Vulkan `VK_KHR_android_surface`. |
| Cross-Process GPU Buffer Sharing (Termux <-> Android App) | **Possible (with constraints)** | `AHardwareBuffer_sendHandleToUnixSocket` / `recvHandleFromUnixSocket` (NDK API 26+) passes gralloc buffers over `AF_UNIX` `SCM_RIGHTS`. | `termux-waycompd` runs in Termux's native Android NDK ABI and transfers pooled `AHardwareBuffer`s to the Android host. |
| Raw `dma-buf` Direct Import into SurfaceFlinger HWC2 | **Unreliable / Restricted** | Kernel 4.14 KGSL-allocated `dma-buf` FDs frequently lack Qualcomm gralloc mapper metadata required by SurfaceFlinger/HWC2. | Import `dma-buf` FDs into `termux-waycompd` via `VK_EXT_external_memory_dma_buf`, then GPU-blit (0 CPU copies) or bind directly into a SurfaceFlinger-blessed `AHardwareBuffer`. |
| Real DRM/KMS Modesetting (`/dev/dri/card0`, DRM Master, Hardware Planes, CRTC Vblank) | **Impossible** | SurfaceFlinger owns the display controller; SELinux and kernel permissions prohibit unprivileged DRM master acquisition. | Do **not** fake `/dev/dri/card0`. Run compositors via their native nested Wayland backends (`wlr_wl_backend`, Aquamarine `CWaylandBackend`) and expose an honest virtual capability boundary. |
| `memfd_create` with `PROT_EXEC` inside `proot` | **Restricted** | Android seccomp/W^X policies block executable `memfd` mappings; `proot` `ptrace` does not bypass kernel seccomp. | Use `memfd` strictly as `PROT_READ | PROT_WRITE` for `wl_shm` pixel buffers, with `ashmem` fallback on older kernels. |

---

## 2. Proposed Architecture & Decision Rationale

`termux-waycomp` uses a **Three-Tier Split Host-Bridge Architecture**:

1. **Android Display & Input Host (`Termux:Waycomp` APK, API 29+)**
   - Owns the Android `SurfaceView`, `ASurfaceControl` hierarchy, Vulkan presenter, input event capture (`KeyEvent`, `MotionEvent`, relative mouse capture, multi-touch), clipboard bridge, and screen rotation / DPI lifecycle.
2. **Termux Native Wayland Parent Host (`termux-waycompd`, Termux NDK ABI)**
   - Runs natively in Termux (**outside** `proot`, linked against Android NDK `libandroid.so` and `libvulkan.so`).
   - Serves as the **parent Wayland compositor** on `$XDG_RUNTIME_DIR/wayland-host-0` (bind-mounted into `proot`).
   - Implements `zwp_linux_dmabuf_v1`, `wl_shm`, `wl_seat`, `wl_output`, `xdg_wm_base`, explicit sync, presentation-time, relative pointer, and pointer constraints.
   - Bridges Linux Wayland buffer semantics (`dma-buf` / `wl_shm`) into Android `AHardwareBuffer` + explicit sync fence FDs sent over `AF_UNIX` (`SCM_RIGHTS`) to `Termux:Waycomp`.
3. **proot Linux Compositor Integration (`termux-waycomp-env` + nested compositor)**
   - Launches unmodified (or minimally configured) Linux compositors (**Sway, SwayFX, Labwc, MangoWC, Wayfire, Hyprland**) inside `proot-distro` using their **nested Wayland backend**.
   - **Socket Isolation**: The nested compositor connects upstream to `WAYCOMP_PARENT_SOCKET` (`wayland-host-0`) as a Wayland client, while creating its own **client-facing** Wayland server socket (`WAYLAND_DISPLAY=wayland-1`) for Linux desktop apps (Kitty, Foot, Firefox, Waybar, Rofi).

### Architectural Trade-Offs (Selected vs. Rejected)

| Decision | Selected Approach | Rejected Alternatives | Why Selected |
| :--- | :--- | :--- | :--- |
| **Compositor Integration** | **Nested Wayland Backend** (`wlr_wl_backend` / Aquamarine `CWaylandBackend`) + optional future `wlr_waycomp` backend | 1. Patching every compositor individually<br>2. Faking `/dev/dri/card0` ioctls via `LD_PRELOAD` / FUSE (`cuse`) | Nested Wayland works out of the box across wlroots `0.17–0.20` and Aquamarine without maintaining forks. Faking DRM/KMS ioctls breaks GBM/Mesa expectations and lies about hardware planes/vblanks. |
| **Host Process Placement** | **Native Termux Daemon (`termux-waycompd`) outside `proot`** | Running the parent Wayland host directly inside `proot` glibc | `proot` glibc binaries cannot directly link Android NDK `libandroid.so` (`AHardwareBuffer_allocate`, `AHardwareBuffer_sendHandleToUnixSocket`). Splitting the daemon into Termux native NDK ABI solves NDK access cleanly while keeping Linux compositors in standard glibc `proot`. |
| **Android Frame Presentation** | **`ASurfaceControl` + `ASurfaceTransaction`** (API 29+) with **Vulkan Swapchain** fallback | 1. CPU `Canvas.drawBitmap`<br>2. Legacy `ANativeWindow_lock` | `ASurfaceTransaction_setBuffer` hands `AHardwareBuffer` + `acquireFenceFd` straight to SurfaceFlinger, eliminating an extra GPU composition pass when SurfaceFlinger promotes the layer to HWC overlay. |
| **Cross-Container Buffer Transport** | **`zwp_linux_dmabuf_v1` -> Vulkan GPU Import/Blit -> Pooled `AHardwareBuffer`** | 1. CPU `glReadPixels` / `wl_shm` streaming<br>2. Blindly passing KGSL FDs to SurfaceFlinger | Avoids CPU pixel copies while guaranteeing SurfaceFlinger compatibility on Android 10 / Kernel 4.14. |
| **Control & Input IPC** | Dedicated binary **`AF_UNIX` `SEQPACKET`/`STREAM` socket** with `SCM_RIGHTS` FD framing | 1. TCP localhost sockets<br>2. Android Binder AIDL from `proot` | `AF_UNIX` supports `SCM_RIGHTS` FD passing (for `AHardwareBuffer`, sync fences, and `memfd`), works across Termux <-> Android APK UIDs via shared app socket/abstract/file descriptor handoff, and adds sub-millisecond latency. |

---

## 3. Component Communication Diagram

```text
+---------------------------------------------------------------------------------------------------+
|                                   ANDROID OS / SURFACEFLINGER                                     |
|  [Display Panel 1080x2340 @ 60Hz] <--- [HWC2 / SurfaceFlinger] <--- [KGSL /dev/kgsl-3d0 (A640)]   |
+-----------------------------------------------^---------------------------------^-----------------+
                                                | ASurfaceTransaction             | Vulkan / Turnip
                                                | (AHardwareBuffer + fenceFd)     | KGSL ioctls
+-----------------------------------------------+---------------------------------|-----------------+
|  ANDROID APK: Termux:Waycomp (API 29+, NDK)   |                                 |                 |
|  +--------------------------------------------+----------+                      |                 |
|  | MainActivity / WaycompSurfaceView (SurfaceControl)    |                      |                 |
|  |  - Touch/Multi-touch/Mouse/Key/Clipboard Capture      |                      |                 |
|  |  - AHBPresenter (ASurfaceTransaction / Vulkan WSI)    |                      |                 |
|  +-------------------------^-----------------------------+                      |                 |
+----------------------------|----------------------------------------------------+-----------------+
                             | AF_UNIX Socket (Control + Input + SCM_RIGHTS AHB/Fence FDs)
                             v
+---------------------------------------------------------------------------------------------------+
|  TERMUX NATIVE LAYER (aarch64-linux-android, outside proot)                                       |
|  +---------------------------------------------------------------------------------------------+  |
|  | termux-waycompd (Parent Wayland Server + Buffer/Sync Bridge)                                |  |
|  |  - Wayland Globals: wl_compositor, wl_shm, wl_seat, wl_output, xdg_wm_base,                 |  |
|  |    zwp_linux_dmabuf_v1, wp_presentation, zwp_linux_explicit_synchronization_v1              |  |
|  |  - AHB Buffer Pool (AHardwareBuffer_allocate / sendHandleToUnixSocket)                      |  |
|  |  - Vulkan GPU Bridge (imports Turnip dma-buf FD -> GPU blit -> AHB + export sync_fd)        |  |
|  |  - Diagnostic Counters (cpu_copies, gpu_copies, import_failures, frame_time_us, dropped)    |  |
|  +----------------------------------------------^----------------------------------------------+  |
+-------------------------------------------------|-------------------------------------------------+
                                                  | $XDG_RUNTIME_DIR/wayland-host-0
                                                  | (AF_UNIX bind-mounted into proot)
+-------------------------------------------------|-------------------------------------------------+
|  PROOT LINUX DISTRO (Arch Linux ARM glibc)      |                                                 |
|  +----------------------------------------------v----------------------------------------------+  |
|  | Target Wayland Compositor (Sway / SwayFX / Labwc / MangoWC / Wayfire / Hyprland)            |  |
|  |  - Backend: wlr_wl_backend (wlroots) or CWaylandBackend (Aquamarine)                        |  |
|  |  - Client-Facing Socket: WAYLAND_DISPLAY=wayland-1                                          |  |
|  |  - Rendering: Turnip Vulkan (VK_KHR_wayland_surface) or Zink GLES2 over Turnip              |  |
|  +----------------------------------------------^----------------------------------------------+  |
|                                                 | WAYLAND_DISPLAY=wayland-1                       |
|  +----------------------------------------------+----------------------------------------------+  |
|  | Linux Desktop Applications (Kitty, Foot, Firefox, Waybar, GTK4/Qt6 apps)                    |  |
|  +---------------------------------------------------------------------------------------------+  |
+---------------------------------------------------------------------------------------------------+
```

---

## 4. Existing Projects Worth Reusing (With License Verification)

| Project | License | What Can Be Reused | What Must Be Adapted / Excluded |
| :--- | :--- | :--- | :--- |
| **Termux:X11** (`termux/termux-x11`) | **GPL-3.0** | `LorieView` Android `SurfaceView` input capture (relative pointer, soft keyboard, stylus, stylus/touch state machine), Binder/FD handoff pattern between Termux CLI and Android APK, preferences UI. | Exclude X11 server (`libXlorie.so`) and XKB-to-X11 logic; replace X11 rendering with `ASurfaceControl` + Vulkan `AHardwareBuffer` Wayland presentation. |
| **wlroots** (`gitlab.freedesktop.org/wlroots/wlroots`) | **MIT** | `backend/wayland` (`wlr_wl_backend`) patterns, `zwp_linux_dmabuf_v1` protocol handling, `wlr_damage_ring` math. | Used unmodified inside `proot` compositors. Do not fork wlroots unless adding a dedicated `wlr_waycomp` backend in Phase 6+. |
| **Aquamarine** (`hyprwm/aquamarine`) | **BSD-3-Clause** | `CWaylandBackend` nested Wayland support, `CAllocator` / DRM-less swapchain patterns. | Study `CWaylandBackend` requirements (pointer constraints, xdg-toplevel, explicit sync, dmabuf feedback) so `termux-waycompd` satisfies Hyprland out of the box. |
| **Mesa Turnip** (`mesa/mesa` `src/freedreno/vulkan`) | **MIT** | Upstream `tu_kgsl.c` WSI/external-memory support (`VK_EXT_external_memory_dma_buf`, `VK_KHR_external_semaphore_fd`). | Consumed as standard Termux/Arch ARM package (`vulkan-freedreno` / `mesa-turnip-kgsl`); never bundle Mesa in our repo. |
| **Weston** (`wayland/weston`) | **MIT** | Reference Wayland nested compositor architecture (`libweston` `wayland-backend`), `presentation-time` clock math. | Reference only; `termux-waycompd` stays minimal and dependency-light. |
| **Wayland Protocols** (`wayland-protocols`) | **MIT** | Official XML protocol specifications (`xdg-shell`, `linux-dmabuf-v1`, `presentation-time`, `viewporter`, `fractional-scale-v1`, `linux-drm-syncobj-v1`). | Generate C headers/code via `wayland-scanner` at build time. |

---

## 5. Dependency & Licensing Analysis

### License Compatibility Boundary
- **Termux:Waycomp Android App (`android/`)**: If incorporating adapted `LorieView` / input code from Termux:X11, the APK module must be licensed under **GPL-3.0-or-later** (or cleanly reimplemented from scratch under **MIT / Apache-2.0** to keep the entire stack permissive). **Recommendation**: Cleanly implement `WaycompSurfaceView` and `InputDispatcher` from scratch under **Apache-2.0** (matching Android AOSP conventions) while studying Termux:X11's UX behavior, keeping **MIT** for `termux-waycompd` and **Apache-2.0** for the Android APK so there is zero GPL propagation risk.
- **Termux Package (`termux-waycomp`)**: **MIT License**. Runtime dependencies:
  - `libwayland-server` (MIT)
  - `libvulkan` / Android NDK `libandroid` + `libnativewindow` (Apache-2.0 / NDK system libs)
  - `libxkbcommon` (MIT) for keymap serialization to nested compositors
  - `proot-distro` (GPL-3.0, invoked as external CLI tool — no linking)

---

## 6. Staged Development Roadmap (Phases 1–9)

1. **Phase 1 — Research & Architecture** *(Current)*: Architecture spec, protocol/compositor matrices, graphics buffer strategy, IPC wire spec.
2. **Phase 2 — Android Host (`Termux:Waycomp`)**: `SurfaceView` + `ASurfaceControl` (`ASurfaceTransaction`) + Vulkan presenter, `AHardwareBuffer_recvHandleFromUnixSocket`, multi-touch/mouse/keyboard/clipboard IPC.
3. **Phase 3 — Termux Integration (`termux-waycomp`)**: `termux-waycompd` skeleton, `AF_UNIX` `SCM_RIGHTS` server, `termux-waycomp` CLI (`start|stop|status|doctor|logs`), `proot` socket bind-mount helper.
4. **Phase 4 — First Nested Compositor**: Minimal `wl_compositor` + `wl_shm` + `xdg_wm_base` + `wl_seat` + `wl_output` parent server running `weston --backend=wayland` or `cage`/`labwc` cleanly.
5. **Phase 5 — wlroots Compatibility**: Full `zwp_linux_dmabuf_v1`, `wp_viewporter`, `wp_fractional_scale_v1`, `zwp_relative_pointer_manager_v1`, `zwp_pointer_constraints_v1`. Validate **Labwc** and **Sway**.
6. **Phase 6 — GPU Zero-Copy Optimization**: Enable Turnip `dma-buf` -> Vulkan GPU import/blit -> pooled `AHardwareBuffer` + explicit sync fence FDs; benchmark CPU/GPU copies, frame pacing, and damage tracking.
7. **Phase 7 — Hyprland / Aquamarine**: Verify `CWaylandBackend` protocol requirements (dmabuf v4 feedback, `linux-drm-syncobj-v1` / `zwp_linux_explicit_synchronization_v1`, `xdg-decoration`, cursor shape) and test Hyprland.
8. **Phase 8 — Broader Compatibility**: Test **SwayFX**, **MangoWC**, **Wayfire**; resolve compositor-specific quirks (`LIBGL_ALWAYS_SOFTWARE` guard, `WLR_RENDERER=vulkan` vs `gles2` over Zink).
9. **Phase 9 — Release & Packaging**: Reproducible Termux `.deb` (`termux-packages` recipe), APK release builds, `termux-waycomp doctor` hardware verification matrix, user documentation.

---

## 7. Concrete First Working Milestone (Milestone 1)

**Goal**: Render a hardware-accelerated 60 Hz frame loop from a minimal nested Wayland compositor (`labwc` or `weston-nested`) inside Termux/proot onto the Redmi K20 Pro's `SurfaceView` with working touch/pointer/keyboard input and verified diagnostic counters:
- `termux-waycomp doctor` passes preflight checks (KGSL readable, Turnip ICD present, API >= 29, `XDG_RUNTIME_DIR` writable).
- `termux-waycomp start` launches `termux-waycompd` and connects to `Termux:Waycomp` APK via `AF_UNIX` socket.
- `labwc` launches inside Arch Linux ARM `proot-distro` with `WAYLAND_DISPLAY` pointing to `termux-waycompd` (`wayland-host-0`) and exposes `wayland-1` to `foot` / `glxgears` (Zink+Turnip).
- Diagnostic counters confirm `cpu_copies_per_frame == 0` on the GPU path, explicit sync fence active, and `renderer != llvmpipe`.
