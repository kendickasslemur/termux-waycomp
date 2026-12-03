# Wayland Protocol Compatibility Matrix & Boundary Design

## Critical Architectural Distinction: Two-Socket Protocol Boundary

Implementing a Wayland global in **`termux-waycompd` (Parent Host Server)** does **NOT** automatically expose that protocol on the **Nested Compositor's Client-Facing Socket (`WAYLAND_DISPLAY=wayland-1`)**.

```text
[Linux App (Firefox/Foot)]
        |  (Client-Facing Socket: wayland-1)
        |  Implements: layer-shell, xdg-shell, screencopy, primary-selection, etc.
        v
[Nested Compositor (Sway / Labwc / Hyprland)]
        |  (Host-Facing Socket: wayland-host-0)
        |  Consumes ONLY what the nested compositor's Wayland backend requests!
        v
[termux-waycompd (Parent Host Server)]
        |  (Android AF_UNIX + SCM_RIGHTS IPC)
        v
[Termux:Waycomp Android APK]
```

Therefore:
- Protocols like **`zwlr_layer_shell_v1`** (Waybar/panels), **`zwlr_screencopy_manager_v1`** (grim/slurp), **`xdg_activation_v1`**, and **`ext_session_lock_v1`** are implemented **by the nested compositor** (Sway/Labwc/Hyprland) for its Linux clients—`termux-waycompd` does NOT need to implement them.
- `termux-waycompd` MUST implement the **host-backend protocols** required by `wlr_wl_backend` (wlroots) and `CWaylandBackend` (Aquamarine), plus clipboard/input/output integration with Android.

---

## Parent Host Server (`termux-waycompd`) Protocol Matrix

| Protocol / Global | Version | Owner Boundary | Priority | Purpose in `termux-waycomp` | Implementation Strategy & Notes |
| :--- | :---: | :--- | :---: | :--- | :--- |
| `wl_compositor` | v5/v6 | Parent Host | **P0** | Surface lifecycle, damage (`damage_buffer`), commit atomicity | Core surface state machine with per-surface `damage_ring` and pending/committed buffer slots. |
| `wl_shm` | v1 | Parent Host | **P0** | CPU shared-memory buffers (`memfd` / `ashmem` fallback) | Required by Wayland spec & cursor surfaces; uploads to GPU staging texture (`gpu_copies = 1`, explicit counter). |
| `wl_output` | v4 | Parent Host | **P0** | Android display geometry, refresh rate, scale, rotation transform | Populated dynamically from Android `DisplayMetrics` + `SurfaceHolder.surfaceChanged`. |
| `wl_seat` (`keyboard`, `pointer`, `touch`) | v8 | Parent Host | **P0** | Input dispatch from Android `MotionEvent` / `KeyEvent` | Maps Android keycodes to Linux `evdev` (`KEY_*`) + XKB keymap; supports multi-touch slots (`wl_touch`). |
| `xdg_wm_base` (`xdg_surface`, `xdg_toplevel`, `xdg_popup`) | v5 | Parent Host | **P0** | Hosts the nested compositor's fullscreen output window | Configures single fullscreen maximized `xdg_toplevel` matching Android SurfaceView size; tracks `ack_configure`. |
| `zwp_linux_dmabuf_v1` | v4 | Parent Host | **P0** | Zero-copy GPU buffer submission from nested compositor | Advertises Turnip-verified DRM fourcc formats (`ARGB8888`, `XRGB8888`, `ABGR8888`, `NV12`) + `DRM_FORMAT_MOD_LINEAR` / supported modifiers; imports via `VK_EXT_external_memory_dma_buf`. |
| `wp_viewporter` | v1 | Parent Host | **P1** | Fractional resolution scaling & viewport cropping | Required by wlroots/Aquamarine when Android display scale or integer/fractional output scaling differs. |
| `wp_fractional_scale_v1` | v1 | Parent Host | **P1** | Crisp HiDPI scaling on 1080p–1440p Android screens | Sends preferred scale factor (`round(density * 120)`) matching Android display DPI. |
| `zwp_linux_explicit_synchronization_v1` | v1 | Parent Host | **P1** | Explicit acquire/release sync fences per surface commit | Maps `acquire_fence` FD to Vulkan external semaphore / `ASurfaceTransaction_setBuffer` fence FD; signals release fence when SurfaceFlinger releases buffer. |
| `linux-drm-syncobj-v1` | v1 | Parent Host | **P1** | Explicit timeline sync required by wlroots 0.18+ / Hyprland | Advertised only if kernel `sync_file` / DRM syncobj emulation is verified in Termux; otherwise omit cleanly so compositors use implicit/explicit v1 sync. |
| `wp_presentation` (`presentation-time`) | v1 | Parent Host | **P1** | Frame presentation timestamps & refresh pacing | Driven by Android `Choreographer` / `ASurfaceTransaction_setOnComplete` callback timestamps. |
| `zwp_relative_pointer_manager_v1` | v1 | Parent Host | **P1** | Unbounded mouse deltas for 3D apps/games & nested WMs | Backed by Android `View.requestPointerCapture()` (API 26+, supported on Android 10!). |
| `zwp_pointer_constraints_v1` | v1 | Parent Host | **P1** | Pointer lock & confinement | Activated alongside Android `requestPointerCapture()` when nested compositor locks pointer. |
| `wl_data_device_manager` + `zwlr_data_control_manager_v1` | v3 / v2 | Parent Host | **P1** | Bidirectional Android <-> Linux clipboard synchronization | Bridges Android `ClipboardManager` text/MIME payloads across `AF_UNIX` control channel. |
| `zwp_primary_selection_device_manager_v1` | v1 | Client-Facing (Nested) | **P2** | Middle-click paste inside Linux apps | Handled by nested compositor; optional host bridge if Termux clipboard sync desired. |
| `zwp_text_input_manager_v3` | v1 | Parent Host + Client | **P2** | Android soft keyboard (IME) text & preedit composition | Translates Android `InputConnection` `commitText`/`setComposingText` into Wayland `text-input-v3` events. |
| `zwp_tablet_manager_v2` | v1 | Parent Host | **P2** | Stylus tilt, pressure, proximity (`AMOTION_EVENT_TOOL_TYPE_STYLUS`) | Mapped from Android `MotionEvent` `AXIS_PRESSURE`, `AXIS_TILT`, `AXIS_DISTANCE`. |
| `zxdg_decoration_manager_v1` | v1 | Parent Host | **P1** | Request server-side decoration suppression | Responds `SSD` / borderless so nested compositor does not draw redundant window titlebars around the phone screen. |
| `zwlr_layer_shell_v1` | v4 | Client-Facing (Nested) | **N/A (Nested)** | Status bars (Waybar), launchers, notifications | Implemented natively by Sway, Labwc, Hyprland, MangoWC, Wayfire on `wayland-1`. |
| `zwlr_screencopy_manager_v1` | v3 | Client-Facing (Nested) | **N/A (Nested)** | Screenshots (`grim`) & screen recording (`wf-recorder`) | Implemented natively by nested compositor on `wayland-1`. |
| `zwlr_output_management_v1` | v4 | Client-Facing (Nested) | **N/A (Nested)** | Runtime output resolution/scale queries (`wlr-randr`) | Nested compositor reflects `wl_output` updates pushed by `termux-waycompd` on Android rotation/resize. |
