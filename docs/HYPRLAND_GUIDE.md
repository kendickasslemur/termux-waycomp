# Hyprland (Aquamarine) Integration Guide for `termux-waycomp`

Hyprland (`0.42+`) uses **Aquamarine** (`CWaylandBackend`) instead of `wlroots`, and renders via **OpenGL ES / EGL** (`wl_egl_window`) rather than Vulkan directly.

## Required Environment on Adreno 640 / Android 10

Inside your Arch Linux ARM `proot-distro`:

```bash
export XDG_RUNTIME_DIR=/tmp/waycomp-runtime
export WAYLAND_DISPLAY=wayland-host-0
export AQ_BACKEND=wayland
export AQ_NO_MODIFIERS=1
export HYPRLAND_NO_SD_NOTIFY=1
export MESA_LOADER_DRIVER_OVERRIDE=kgsl
export GALLIUM_DRIVER=zink
export TU_DEBUG=noconform
Hyprland
```

Or via the helper CLI:

```bash
termux-waycomp start
termux-waycomp launch archlinux Hyprland
```

## Technical Notes
1. **Zink over Turnip**: Hyprland's GLES2 renderer executes on Adreno 640 through Mesa Zink (`GALLIUM_DRIVER=zink`) backed by Turnip KGSL (`/dev/kgsl-3d0`).
2. **Modifier Negotiation**: `AQ_NO_MODIFIERS=1` prevents Aquamarine from failing when Kernel 4.14 KGSL reports unsupported tiled DRM modifiers across the `proot` boundary; buffers fall back to `DRM_FORMAT_MOD_LINEAR`.
3. **Systemd Suppression**: `HYPRLAND_NO_SD_NOTIFY=1` prevents startup hangs inside `proot` where `systemd` is absent.
