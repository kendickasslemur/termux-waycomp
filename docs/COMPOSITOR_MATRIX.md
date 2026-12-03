# Compositor Compatibility Matrix & Backend Strategy

## 1. Strategic Rule: Shared Infrastructure Over Per-Compositor Forks

We do **not** fork or maintain custom patches for Sway, Labwc, Hyprland, Wayfire, or MangoWC.
Instead, `termux-waycomp` uses a **two-layer compatibility strategy**:
1. **Primary Tier — Native Nested Wayland Backends (`wlr_wl_backend` / Aquamarine `CWaylandBackend`)**:
   Every major target compositor already ships a first-class Wayland backend designed to run nested inside a parent Wayland server. By making `termux-waycompd` a compliant, hardware-accelerated parent Wayland server with `zwp_linux_dmabuf_v1` + `wl_seat` + `xdg_wm_base` + `wp_presentation` + `zwp_relative_pointer_manager_v1`, all target compositors run unmodified.
2. **Compatibility Wrapper Tier (`termux-waycomp-launch` env & Vulkan/GL routing)**:
   Configures `WAYLAND_DISPLAY`, `WLR_BACKENDS=wayland`, `WLR_RENDERER`, `MESA_LOADER_DRIVER_OVERRIDE=kgsl`, `AQ_BACKEND=wayland`, and `XKB_DEFAULT_*` cleanly inside `proot` without altering user dotfiles.

---

## 2. Target Compositor Matrix

| Compositor | Ecosystem / Backend | Target Upstream Versions | License | Required Parent Host Protocols | GPU Rendering Path on Adreno 640 (Android 10) | Expected Compatibility & Known Quirks |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **Labwc** | `wlroots` (`wlr_wl_backend`) | `0.7.x` (`wlroots 0.17`), `0.8.x` (`wlroots 0.18`), `0.9.x` (`wlroots 0.19/0.20`) | **GPL-3.0** | `wl_compositor`, `wl_shm`, `xdg_wm_base`, `wl_seat`, `wl_output`, `zwp_linux_dmabuf_v1` | `WLR_RENDERER=vulkan` (Turnip native) or `WLR_RENDERER=gles2` (Zink over Turnip) | **Tier 1 Initial Target.** Lightweight stacking WM; minimal startup dependencies; no mandatory systemd/logind (`seatd` not required when `WLR_BACKENDS=wayland`). |
| **Sway** | `wlroots` (`wlr_wl_backend`) | `1.9` (`wlroots 0.17`), `1.10` (`wlroots 0.18`), `1.11` (`wlroots 0.19`) | **MIT** | Same as Labwc + `wp_viewporter`, `zwp_relative_pointer_manager_v1`, `zwp_pointer_constraints_v1` | `WLR_RENDERER=vulkan` (Turnip) or `gles2` (Zink) | **Tier 1 Initial Target.** Requires `XDG_RUNTIME_DIR` and `sway` IPC socket writable inside `proot`; `WLR_BACKENDS=wayland` bypasses `libseat`/DRM entirely. |
| **SwayFX** | `wlroots` + `scenefx` (`wlr_wl_backend`) | `0.4.x` (`wlr 0.17` / `scenefx 0.1`), `0.5.x` (`wlr 0.18` / `scenefx 0.3`) | **MIT** | Same as Sway | **`WLR_RENDERER=gles2` via Zink + Turnip** (SceneFX requires GLES2 shaders; Vulkan renderer is NOT supported by SceneFX) | **Tier 2 Target.** Must explicitly set `WLR_RENDERER=gles2` + `GALLIUM_DRIVER=zink` + `MESA_LOADER_DRIVER_OVERRIDE=kgsl`; blur/rounded-corner shaders exercise GPU memory bandwidth heavily. |
| **MangoWC** (`mangowm/mango`) | `wlroots` (`wlr_wl_backend`, `dwl`-derived) | Tracks `wlroots 0.19` / `0.20` | **GPL-3.0** (with MIT/CC0 components) | Same as Sway + `wp_fractional_scale_v1` | `WLR_RENDERER=vulkan` or `gles2` (Zink) | **Tier 2 Target.** Fast C codebase; verify wlroots `0.19/0.20` `wlr_linux_dmabuf_v1` v4 feedback table compatibility. |
| **Wayfire** | `wlroots` (`wlr_wl_backend`, C++ GLES2) | `0.8.x` (`wlr 0.17`), `0.9/0.10` (`wlr 0.18`), `0.11` (`wlr 0.19`) | **MIT** | Same as Sway + `zxdg_decoration_manager_v1` | **`WLR_RENDERER=gles2` via Zink + Turnip** (Wayfire plugins use OpenGL ES) | **Tier 2 Target.** Heavy GLES shader usage; requires Turnip `TU_DEBUG` clean handling and explicit sync to avoid frame drops in 3D cube/wobbly effects. |
| **Hyprland** | **Aquamarine** (`CWaylandBackend`) | `0.42+` (`aquamarine` `0.4+` – `0.8+`) | **BSD-3-Clause** | `wl_compositor`, `xdg_wm_base`, `zxdg_decoration_manager_v1`, `zwp_linux_dmabuf_v1` (v4 feedback), `wl_seat`, `wp_fractional_scale_v1`, `zwp_relative_pointer_manager_v1` | OpenGL ES (`Zink` over Turnip); Aquamarine uses `wl_display_connect` in `CWaylandBackend` | **Tier 2 Dedicated Milestone (Phase 7).** Aquamarine's `CWaylandBackend` fails if `zwp_linux_dmabuf_v1` v4 default feedback or `xdg_wm_base` configure sequence is incomplete. Also check `HYPRLAND_NO_SD_NOTIFY=1` and `AQ_NO_MODIFIERS` / `AQ_BACKEND=wayland` in `proot`. |

---

## 3. Why Virtual `/dev/dri/card0` Spoofing Is Rejected as the Primary Path

Some experimental wrappers attempt to intercept `open("/dev/dri/card0")` and `drmIoctl()` via `LD_PRELOAD`. This breaks across modern compositors because:
1. **wlroots 0.18/0.19** and **Aquamarine** probe `udev` / `libdrm` device enumeration, `drmModeGetResources`, `DRM_CLIENT_CAP_ATOMIC`, `DRM_IOCTL_MODE_CREATE_DUMB`, `DRM_IOCTL_PRIME_HANDLE_TO_FD`, and `libseat` VT switching before opening an output.
2. **GBM (`libgbm`)** relies on `gbm_bo_create` matching the exact kernel DRM driver name (`msm` vs `kgsl`). Turnip is a Vulkan ICD (`libvulkan_freedreno.so`), **not** a kernel KMS driver, and does not provide a `msm_drm` KMS modesetting pipe.
3. **Honest Virtual DRM Layer (`waycomp_drm_virt`)**: Inside `termux-waycomp`, our `drm_virt` module is strictly a **userspace buffer/capability descriptor & render-capability negotiator** (querying real Vulkan `VkPhysicalDevice` properties, supported `VkFormat` modifiers, and `AHardwareBuffer` compatibility). It **never** fabricates fake CRTCs, fake connectors, or fake hardware overlay planes.
