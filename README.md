# termux-waycomp

Universal, hardware-accelerated Wayland compatibility infrastructure for non-root Android and Termux `proot-distro` Linux environments (targeting Xiaomi Redmi K20 Pro / Snapdragon 855 / Adreno 640 / Android 10 API 29+ and newer ARM64 devices).

> **For AI Agents & New Contributors**: Read [`AGENTS.md`](./AGENTS.md) first for architecture invariants, thread-safety/NDK constraints, verified vs. pending status, and exact build/sanitizer commands.

## Architecture Overview
- **Android Host (`android/`)**: `Termux:Waycomp` APK (Java + NDK C++20) owning a fullscreen `SurfaceView` -> `ASurfaceControl_createFromWindow` (`API 29+`) / Vulkan fallback presenter, `Choreographer` vsync, input forwarding, and `LocalServerSocket("termux-waycomp-host")`.
- **Termux Native Host (`termux-waycomp/`)**: `termux-waycompd` runs in Termux's native Android ABI (outside `proot`) so it can link `libandroid.so` and `libvulkan.so`, host the parent Wayland socket (`$XDG_RUNTIME_DIR/wayland-host-0`), import Turnip `dma-buf` buffers, and transfer pooled `AHardwareBuffer`s + sync fences over `AF_UNIX` `SCM_RIGHTS`.
- **`proot` Compositors (`termux-waycomp/scripts/termux-waycomp-proot-env.sh`)**: Runs unmodified **Labwc**, **Sway**, **SwayFX**, **MangoWC**, **Wayfire**, and **Hyprland** via their nested Wayland backends (`wlr_wl_backend` / Aquamarine `CWaylandBackend`) while isolating the client socket (`wayland-1`).

## Repository Layout
- `AGENTS.md` — Complete zero-prior-context engineering contract, file map, invariants, and verification commands for AI agents.
- `docs/` — [`ARCHITECTURE.md`](docs/ARCHITECTURE.md), [`GRAPHICS_BUFFER_STRATEGY.md`](docs/GRAPHICS_BUFFER_STRATEGY.md), [`PROTOCOL_MATRIX.md`](docs/PROTOCOL_MATRIX.md), [`COMPOSITOR_MATRIX.md`](docs/COMPOSITOR_MATRIX.md), [`HYPRLAND_GUIDE.md`](docs/HYPRLAND_GUIDE.md), and [`INSTALL.md`](docs/INSTALL.md).
- `termux-waycomp/` — Native Termux C11 infrastructure (`waycomp_core`, `termux-waycompd`, `termux-waycomp` CLI, `proot-distro` launcher, Termux package recipe, C11 ASan/UBSan/TSan tests).
- `android/` — `Termux:Waycomp` Android Gradle + NDK C++20 APK project (`arm64-v8a`, `minSdk = 29`, `compileSdk = 34`).
- `.github/workflows/ci.yml` — Automated GitHub Actions pipeline building C11 sanitizer tests, Linux host binaries, Android `arm64-v8a` Termux binaries, `Termux:Waycomp` Debug APK, and the web workbench on every push.
- `src/` & `server.ts` — Interactive Architecture, Graphics Simulator, Protocol/Compositor Matrix, and Native Source/Doctor Workbench.

## CI Artifacts (On Push to Any Branch)
Pushing to GitHub (or triggering **Workflow Dispatch**) runs `.github/workflows/ci.yml` and produces downloadable artifacts:
- `TermuxWaycomp-debug-apk` (`app-debug.apk` — Android 10+ `arm64-v8a` display host with 3-finger tap IME toggle)
- `termux-waycomp-android-arm64` (`termux-waycomp`, Wayland-enabled `termux-waycompd`, `termux-waycomp-proot-env.sh`, `termux-waycomp.conf`)
- `termux-waycomp-linux-x86_64` (Wayland-header Linux host build)

See [`docs/INSTALL.md`](docs/INSTALL.md) for step-by-step installation and phone launch instructions.

The Android app's settings screen (fullscreen, orientation, keep-screen-on, and the configurable extra keys bar) is described in [`docs/ANDROID_UI.md`](docs/ANDROID_UI.md). The virtual cursor and touch modes are not implemented yet.

## License
- `termux-waycomp/` core C11 infrastructure: **MIT**
- `android/` Android host application: **Apache-2.0**
