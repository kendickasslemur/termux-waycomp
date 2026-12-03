# termux-waycomp — Installation & Usage Guide

## 1. Prerequisites
- Android 10 (API Level 29) or newer (`arm64-v8a`, tested target: Xiaomi Redmi K20 Pro / SM8150 / Adreno 640).
- Termux (F-Droid / GitHub release) + `proot-distro` (no root, no KVM required).
- Inside your `proot-distro` (e.g., Arch Linux ARM): Mesa Turnip (`vulkan-freedreno` / KGSL build), `mesa` (Zink), and your desired compositor (`labwc`, `sway`, `swayfx`, `wayfire`, `mangowm`, or `hyprland`).

## 2. Option A: Install Prebuilt GitHub Actions CI Artifacts (Recommended)
1. Push or run **Actions -> `termux-waycomp CI`** on GitHub (`workflow_dispatch` or any commit push).
2. Download two artifacts from the workflow run:
   - **`TermuxWaycomp-debug-apk`** -> extract `app-debug.apk` and install it on your phone.
   - **`termux-waycomp-android-arm64`** -> extract `termux-waycomp`, `termux-waycompd` (statically linked with `libwayland-server` + Wayland protocols), `termux-waycomp-proot-env.sh`, and `termux-waycomp.conf`.
3. In Termux, copy the ARM64 binaries into `$PREFIX/bin/`:
   ```bash
   mkdir -p "$PREFIX/bin" "$PREFIX/etc"
   cp termux-waycomp termux-waycompd termux-waycomp-proot-env.sh "$PREFIX/bin/"
   chmod +x "$PREFIX/bin/termux-waycomp" "$PREFIX/bin/termux-waycompd" "$PREFIX/bin/termux-waycomp-proot-env.sh"
   cp termux-waycomp.conf "$PREFIX/etc/"
   ```

## 3. Option B: Building Natively Inside Termux
```bash
pkg install cmake ninja clang wayland wayland-protocols libxkbcommon vulkan-headers vulkan-loader-android
cmake -S termux-waycomp -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
cmake --install build --prefix "$PREFIX"
```

## 4. Running on Phone (Termux + Termux:Waycomp)
1. Verify hardware capability first in Termux:
   ```bash
   termux-waycomp doctor
   ```
2. Open the **Termux:Waycomp** Android app (keep it running / switch back to Termux via notification or split-screen).
3. In Termux, start the native Waycomp host daemon (this also auto-exposes the Wayland socket and configures `/etc/profile.d/termux-waycomp.sh` inside your installed `proot-distro` distros):
   ```bash
   termux-waycomp start
   ```
4. Log into your `proot-distro` normally and start your compositor directly:
   ```bash
   proot-distro login archlinux
   # Inside proot, just run your compositor:
   Hyprland
   # Or: labwc, sway, swayfx, wayfire, mangowm
   ```
   *(If you install a new `proot-distro` after starting the daemon, run `termux-waycomp setup` or restart `termux-waycomp` once. You can also launch from Termux in one command with `termux-waycomp launch archlinux Hyprland`.)*
5. Switch to the **Termux:Waycomp** Android app to interact with your desktop:
   - **Touchscreen**: Direct multi-touch forwarding (`wl_touch`).
   - **3-finger quick tap**: Toggle Android's on-screen keyboard (`IME`) anytime.
   - **USB/Bluetooth Mouse & Keyboard**: Full cursor, scroll wheel, button, modifier, US-QWERTY XKB, and captured relative pointer support.
   - **Clipboard**: Bidirectional Android <-> Wayland UTF-8 clipboard sync (`wl_data_device_manager`).
6. Inspect logs or stop when finished:
   ```bash
   termux-waycomp status
   termux-waycomp logs
   termux-waycomp stop
   ```
