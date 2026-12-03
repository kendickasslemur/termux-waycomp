# AGENTS.md — AI Engineering Onboarding & Architecture Contract

This document gives any AI coding agent or systems engineer **complete context to work safely on `termux-waycomp` with zero prior conversation history**. Read this file before modifying any C, C++, Java, CMake, Gradle, shell, or TypeScript files.

---

## 1. Project Mission & Reference Hardware

`termux-waycomp` is a hardware-accelerated Wayland compatibility infrastructure enabling unmodified Linux Wayland compositors (**Labwc**, **Sway**, **SwayFX**, **MangoWC**, **Wayfire**, **Hyprland**) to run on **non-root Android** inside Termux `proot-distro` using Android's native graphics stack and the device's real GPU.

### Reference Target
- **Device**: Xiaomi Redmi K20 Pro (Qualcomm Snapdragon 855 / `SM8150`)
- **GPU**: Qualcomm Adreno 640 (`aarch64`)
- **OS / Kernel**: Android 10 (API 29, MIUI 12.0.6), Linux Kernel 4.14
- **Environment**: Non-root Termux + Arch Linux ARM `proot-distro` (no root, no custom kernel, no KVM)
- **GPU Reality**:
  - `/dev/kgsl-3d0` is writable; Mesa **Turnip** Vulkan 1.3 (`kgsl` winsys) works inside Termux and `proot`.
  - `/dev/dri/card0` and `/dev/dri/renderD128` are restricted or absent; SurfaceFlinger owns display hardware.
  - Raw KGSL `dma-buf` FDs allocated inside `proot` often lack Qualcomm gralloc private metadata needed by SurfaceFlinger HWC2.

---

## 2. Three-Tier Architecture (Why It Is Split This Way)

```text
[Android APK: Termux:Waycomp]  (Java + NDK C++20, API 29+, Apache-2.0)
   ^   SurfaceView -> ANativeWindow -> ASurfaceControl_createFromWindow
   |   Receives pooled AHardwareBuffers + acquire_fence_fd; sends release fences,
   |   Choreographer vsync, input (touch/mouse/key), display metrics, clipboard
   |
   |  AF_UNIX + SCM_RIGHTS binary IPC (abstract socket "termux-waycomp-host")
   v
[Termux Native Daemon: termux-waycompd]  (C11, Termux NDK ABI OUTSIDE proot, MIT)
   ^   Runs outside proot so it can link libandroid.so + libvulkan.so
   |   Hosts parent Wayland socket: $XDG_RUNTIME_DIR/wayland-host-0
   |   Imports Turnip dma-buf -> Vulkan blit -> pooled AHardwareBuffer
   |
   |  Bind-mounted $XDG_RUNTIME_DIR -> /tmp/waycomp-runtime inside proot
   v
[proot Compositor: Labwc / Sway / SwayFX / MangoWC / Wayfire / Hyprland]
       Connects upstream via wlr_wl_backend or Aquamarine CWaylandBackend (wayland-host-0)
       Serves Linux desktop apps on its own client socket: WAYLAND_DISPLAY=wayland-1
```

---

## 3. Non-Negotiable Engineering Invariants (Do Not Break These)

1. **Never spoof DRM KMS master**: `waycomp_drm_probe_caps()` must NEVER claim `drm_kms_master_available = true` or advertise unsupported modifiers/formats. Do not fake `/dev/dri/card0`.
2. **Never enable silent software rendering (`llvmpipe`)**: If neither `/dev/kgsl-3d0` nor `/dev/dri/renderD128` is writable, `termux-waycompd` MUST exit non-zero (`exit 2`) unless `WAYCOMP_ALLOW_SW_RENDER=1` is explicitly set in the environment.
3. **Android API 29 (`minSdk = 29`) NDK compatibility**:
   - Use `ANativeWindow_fromSurface(env, surface)` + `ASurfaceControl_createFromWindow(parent_win, ...)` (API 29+).
   - **DO NOT** call `ASurfaceControl_fromJava()` (introduced in API 34 — breaks Android 10–13 builds/targets).
   - **DO NOT** invent `ASurfaceControl_acquire()` (does not exist in `<android/surface_control.h>`). Lifetime across async `ASurfaceTransaction_setOnComplete` callbacks is managed via `std::shared_ptr<SurfaceControlHolder>`.
   - Any Android `startForeground()` `Notification.Builder` MUST include `.setSmallIcon(...)` or Android throws `IllegalArgumentException` at runtime.
4. **Thread-safety & POSIX FD ownership**:
   - `waycomp_diag_counters_t` owns a `pthread_mutex_t lock`. Never read/write `diag` fields unlocked from outside `diag_counters.c`; always use `waycomp_diag_set_backend()`, `waycomp_diag_next_frame_seq()`, `waycomp_diag_record_frame()`, `waycomp_diag_format_json()`. Never call `waycomp_diag_init()` twice without `waycomp_diag_destroy()`.
   - `waycomp_vk_bridge_t` owns `send_lock` so multi-threaded `SOCK_STREAM` writes (especially 2-step `WAYCOMP_MSG_AHB_REGISTER` followed by `AHardwareBuffer_sendHandleToUnixSocket`) never interleave.
   - `waycomp_jni.cpp`: Never `close(g_client_fd)` from another thread while `nativeAttachIpcFd()` is blocked in `recvmsg(sockFd)`. Call `shutdown(old_fd, SHUT_RDWR)` under `g_ipc_mu`, and let the owning reader thread call `close(sockFd)` on exit.
   - `WaycompService.java`: Spawn a dedicated worker thread per accepted `LocalSocket` so `acceptThread` never blocks inside `nativeAttachIpcFd()`.
5. **Overflow & IPC Wire Safety**:
   - `waycomp_ipc_send_msg()` checks `fd_count > WAYCOMP_MAX_FDS_PER_MSG` **before** narrowing `size_t` to `uint32_t`.
   - `waycomp_ipc_recv_msg()` drains `SCM_RIGHTS` FDs and closes excess FDs on `MSG_CTRUNC` / validation errors so FDs never leak.
   - `damage_ring.c` performs all coordinate edge math in `int64_t` and sets `coalesced = true` when saturated (>16 rects).
   - `dmabuf_validator.c` validates stride*height+offset in `uint64_t` and enforces `end <= UINT32_MAX` (`-EOVERFLOW`).
6. **Clean Socket Boundary**: Never mix parent Wayland socket (`wayland-host-0`) with the nested compositor's client socket (`wayland-1`).

---

## 4. Repository Map & File Responsibilities

### `termux-waycomp/` (MIT License · C11 + CMake)
- `CMakeLists.txt` — Builds `waycomp_core` static lib, `termux-waycomp` CLI, `termux-waycompd` daemon, and `waycomp_core_tests`. Uses `wayland-scanner` + `wayland-protocols` (when present on Linux or Termux `TERMUX_PREFIX`) to generate `xdg-shell`, `linux-dmabuf-unstable-v1`, `linux-explicit-synchronization-unstable-v1`, `presentation-time`, `viewporter`, `fractional-scale-v1`, `relative-pointer-unstable-v1`, and `pointer-constraints-unstable-v1`. Skips host `PkgConfig` during standalone Android NDK CI cross-compiles.
- `include/waycomp_ipc.h` — Packed binary wire headers (`WAYCOMP_IPC_MAGIC = 0x57434D50`), message types (`HELLO`, `OUTPUT_CONFIG`, `AHB_REGISTER/UNREGISTER`, `FRAME_COMMIT/RELEASE`, `VSYNC_TICK`, `INPUT_*`, `CLIPBOARD_SET`, `STATS_QUERY/REPLY`).
- `include/waycomp_drm_virt.h` / `src/drm_virt.c` — Honest capability probing (`/dev/kgsl-3d0` existence + `R_OK|W_OK`, `/dev/dri/renderD128`, Vulkan loader & Mesa Turnip ICD paths, `memfd_create`, `/dev/ashmem`, `proot` detection via `TracerPid`/env, supported DRM fourccs + `LINEAR` modifier).
- `include/waycomp_damage.h` / `src/damage_ring.c` — Overflow-safe damage region accumulator & coalescer (`WAYCOMP_MAX_DAMAGE_RECTS = 16`).
- `include/waycomp_diag.h` / `src/diag_counters.c` — Mutex-protected telemetry counters, overflow-safe EMA8 latency math, and JSON escaping serializer.
- `include/waycomp_wl.h` / `src/wl_surface_state.c` — 4-slot `AHardwareBuffer` pool (`waycomp_ahb_pool_*`, including `sent_to_android` registration tracking) and double-buffered `wl_surface` pending/current state with safe FD transfer/close.
- `include/waycomp_dmabuf.h` / `src/dmabuf_validator.c` — Plane geometry, stride, modifier, `fstat` backing-size, and 4 GiB overflow validator.
- `src/ipc_wire.c` — Exact `sendmsg`/`recvmsg` `SCM_RIGHTS` FD passing with `MSG_NOSIGNAL` and `MSG_CMSG_CLOEXEC`.
- `include/waycomp_vk_bridge.h` / `src/vk_ahb_bridge.c` — Vulkan instance/device + per-slot `AHardwareBuffer_allocate` + dynamic `VK_EXT_external_memory_dma_buf` -> `vkCmdBlitImage` (hardware BGRA/RGBA swizzle) -> `SYNC_FD` export + `waycomp_vk_bridge_submit_shm()` (`wl_shm` CPU upload fallback) + atomic `WAYCOMP_MSG_AHB_REGISTER`/`AHardwareBuffer_sendHandleToUnixSocket` + `WAYCOMP_MSG_FRAME_COMMIT` submission bridge (`#ifdef __ANDROID__`). Lock hierarchy invariant: `bridge->send_lock` -> `pool->lock` -> `diag->lock` (never invert).
- `src/waycomp_host.c` — `termux-waycompd` daemon: `sigaction` shutdown, `O_NOFOLLOW` PID file, `waycomp-ctl.sock` JSON telemetry server, non-blocking `AF_UNIX` abstract `\0termux-waycomp-host` Android client integrated into `wl_event_loop` (dispatching `OUTPUT_CONFIG`, `VSYNC_TICK`, `FRAME_RELEASE`, `INPUT_KEY` + XKB modifier state, `INPUT_POINTER`, `INPUT_TOUCH`, `CLIPBOARD_SET`), per-surface state (cursor vs. toplevel isolation), US-QWERTY XKB keymap memfd, bidirectional `wl_data_device_manager` clipboard, and parent Wayland globals (`wl_shm`, `wl_compositor`, `wl_output`, `wl_seat` + generated protocols).
- `src/cli/waycomp_ctl.c` — `termux-waycomp` CLI (`start [--foreground]`, `stop`, `status`, `doctor`, `logs`, `launch <distro> <compositor>`). Resolves sibling `termux-waycompd` and `termux-waycomp-proot-env.sh`, verifies `/proc/<pid>/comm`, validates identifiers.
- `scripts/termux-waycomp-proot-env.sh` — `proot-distro` launcher selecting compositor-specific backends (`WLR_RENDERER=vulkan` for Labwc/Sway/MangoWC; `WLR_RENDERER=gles2` + Zink for SwayFX/Wayfire; `AQ_BACKEND=wayland` + `AQ_NO_MODIFIERS=1` + `HYPRLAND_NO_SD_NOTIFY=1` for Hyprland).
- `etc/termux-waycomp.conf` — Default runtime configuration template.
- `packaging/termux/build.sh` — `termux-packages` build recipe skeleton.
- `tests/test_core.c` — Deterministic C11 + pthread unit & concurrency test suite (IPC, damage, dmabuf, DRM caps, surface double-buffer, AHB pool, TSan diag/pool, and `vk_ahb_bridge` dmabuf/shm submit/release/TSan).

### `android/` (Apache-2.0 License · Java 17 + NDK C++20 · Gradle 8.7 / AGP 8.5.0)
- `build.gradle.kts`, `settings.gradle.kts`, `gradle.properties`, `app/build.gradle.kts` — Root & app Gradle build (`compileSdk = 34`, `minSdk = 29`, `abiFilters += "arm64-v8a"`, `ndk;26.3.11579264`, `cmake;3.22.1`).
- `app/src/main/AndroidManifest.xml` — Fullscreen Activity + `specialUse` foreground service + Vulkan 1.1 feature requirement.
- `app/src/main/cpp/CMakeLists.txt` — Resolves `REPO_ROOT` (`../../../../..`) to compile `ipc_wire.c` + `diag_counters.c` alongside JNI C++20 sources.
- `app/src/main/cpp/ahb_presenter.cpp` — `ASurfaceControl_createFromWindow` child layer presenter, AHB ID cache, damage rect forwarding, `ASurfaceTransaction_setOnComplete` fence release callback, and Vulkan fallback handoff (`waycomp_vk_fallback_present`).
- `app/src/main/cpp/vk_renderer.cpp` — Complete Vulkan `VK_KHR_android_surface` hardware GPU selector, `VkDevice`, `VkSwapchainKHR`, `VK_ANDROID_external_memory_android_hardware_buffer` import, and blit-to-swapchain fallback presenter.
- `app/src/main/cpp/waycomp_jni.cpp` — `JNI_OnLoad`, Activity lifecycle registration, JNI exports for `WaycompSurfaceView`, `WaycompService`, `MainActivity`, cached `OutputConfig` replay on IPC connect/`HELLO`, IPC read loop + `send_ipc_packet()`, and safe `jbyteArray` reverse `WAYCOMP_MSG_CLIPBOARD_SET` dispatch (avoids JNI Modified UTF-8 crash on 4-byte emojis).
- `app/src/main/java/com/termux/waycomp/MainActivity.java` — Immersive activity, bidirectional clipboard sync (`writeClipboardTextFromNative` on UI thread), service startup.
- `app/src/main/java/com/termux/waycomp/WaycompSurfaceView.java` — `SurfaceHolder.Callback`, `Choreographer.FrameCallback`, multi-touch, mouse hover/scroll/buttons, captured relative pointer, `InputConnection` soft-keyboard typing + 3-finger tap IME toggle, key dispatch.
- `app/src/main/java/com/termux/waycomp/WaycompService.java` — Sticky foreground service + abstract `LocalServerSocket("termux-waycomp-host")` multi-threaded IPC acceptor.
- `app/src/main/java/com/termux/waycomp/InputDispatcher.java` — Android `KeyEvent` + ASCII char -> Linux evdev keycode mapper.
- `app/src/main/java/com/termux/waycomp/settings/` — `WaycompSettings` (typed SharedPreferences `waycomp_settings`, single source of defaults) and `SettingsActivity` (framework `PreferenceFragment`, XML at `res/xml/waycomp_preferences.xml`). `MainActivity.applySettings()` re-applies fullscreen, orientation, keep-screen-on, and extra keys on every `onResume`.
- `app/src/main/java/com/termux/waycomp/extrakeys/` — `ExtraKeySpec` (pure-Java key-name table and layout parser, Android-free, JVM-tested) and `ExtraKeysBar` (latching CTRL/ALT/SHIFT row; sends through `WaycompSurfaceView.sendKey()` -> existing `nativeSendKeyEvent`).
- `app/src/test/java/` — JVM unit tests (JUnit 4), run in CI by `gradle testDebugUnitTest`. Android-free logic only.

### `docs/`
- `ARCHITECTURE.md` — Feasibility analysis, 3-tier topology, trade-offs, licensing, Milestones 1–9.
- `GRAPHICS_BUFFER_STRATEGY.md` — Detailed KGSL / Turnip / `dma-buf` -> Vulkan -> `AHardwareBuffer` -> `ASurfaceControl` sync pipeline.
- `PROTOCOL_MATRIX.md` — Parent-host vs. delegated-nested Wayland protocol boundary.
- `COMPOSITOR_MATRIX.md` — Per-compositor backend/renderer/quirk notes (Labwc, Sway, SwayFX, MangoWC, Wayfire, Hyprland).
- `HYPRLAND_GUIDE.md` — Aquamarine `CWaylandBackend` integration details.
- `INSTALL.md` — GitHub Actions artifact install, Termux build & launch instructions.

### Web Architecture Workbench (`src/`, `server.ts`)
- Interactive React 19 + Vite + Tailwind CSS + Express workbench on port `3000` (`npm run dev`), with unit-tested simulation model (`src/data/waycompModel.ts`, `src/data/waycompModel.test.ts`), live `termux-waycomp doctor` probe (`/api/host-probe` — clarifies that it probes the web host container rather than the user's phone), and read-only source explorer (`/api/repo/tree`, `/api/repo/file`).
- Note: Uses `bun.lock` (no `package-lock.json`), so CI uses `npm install --no-audit --no-fund` rather than `npm ci`.

---

## 5. Honest Verification Status & Known Open Gaps

### Currently Verified Locally (x86_64 Linux container)
- `waycomp_core` + `vk_ahb_bridge.c` + `tests/test_core.c`: Compiles and passes with `-std=c11 -Wall -Wextra -Werror` under **ASan+UBSan** and **ThreadSanitizer (TSan)**.
- `termux-waycomp` CLI & `termux-waycompd` daemon (control-plane mode): Compiles cleanly; verified `doctor`, no-GPU silent-fallback refusal (`exit 2`), and `WAYCOMP_ALLOW_SW_RENDER=1` `start`/`status`/`stop`/`logs` lifecycle.
- `termux-waycomp-proot-env.sh`: Passes `sh -n`.
- Web Workbench: Passes `tsx --test src/data/waycompModel.test.ts` (4/4), `npm run lint` (`tsc --noEmit`), `npm run build`, and headless Chromium smoke check.

### Compiled in GitHub Actions CI & Tested on Physical Android Hardware
- **Android APK & Termux NDK arm64-v8a cross-compile (with static `libwayland-server.a` + generated `wayland-protocols`)**: Configured in `.github/workflows/ci.yml` (`android-apk-ndk` & `termux-arm64-ndk` jobs), not executed locally because Android NDK/Gradle are absent in this container.
- **Wayland server globals & generated `wayland-protocols`**: `waycomp_host.c` Wayland bindings (`WAYCOMP_HAS_WAYLAND_SERVER` + generated protocol headers) compile in `c11-core-sanitizers` and `termux-arm64-ndk` CI jobs and native Termux builds.
- **On-Device Bring-Up on Redmi K20 Pro (Adreno 640)**: Execute Milestone 1 (`labwc` + `foot` at 60 Hz, `cpu_copies_per_frame == 0`), verify Turnip `dma-buf` linear tiling / `VK_EXT_external_memory_dma_buf` compatibility on kernel 4.14, then test Sway, Hyprland, SwayFX, Wayfire, and MangoWC.

---

## 6. Standard Verification Commands

```bash
# 1. C11 Core + vk_ahb_bridge + ASan + UBSan
gcc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -g -Itermux-waycomp/include \
  termux-waycomp/src/ipc_wire.c termux-waycomp/src/drm_virt.c termux-waycomp/src/damage_ring.c \
  termux-waycomp/src/diag_counters.c termux-waycomp/src/wl_surface_state.c \
  termux-waycomp/src/dmabuf_validator.c termux-waycomp/src/vk_ahb_bridge.c \
  termux-waycomp/tests/test_core.c -lpthread -o /tmp/test_core_asan && /tmp/test_core_asan

# 2. C11 Core + vk_ahb_bridge + ThreadSanitizer
gcc -std=c11 -Wall -Wextra -Werror -fsanitize=thread -g -Itermux-waycomp/include \
  termux-waycomp/src/ipc_wire.c termux-waycomp/src/drm_virt.c termux-waycomp/src/damage_ring.c \
  termux-waycomp/src/diag_counters.c termux-waycomp/src/wl_surface_state.c \
  termux-waycomp/src/dmabuf_validator.c termux-waycomp/src/vk_ahb_bridge.c \
  termux-waycomp/tests/test_core.c -lpthread -o /tmp/test_core_tsan && /tmp/test_core_tsan

# 3. Shell Launcher Syntax
sh -n termux-waycomp/scripts/termux-waycomp-proot-env.sh

# 4. Linux Host CMake Build (when libwayland-dev + wayland-protocols + libvulkan-dev are installed)
cmake -S termux-waycomp -B build-linux -G Ninja && cmake --build build-linux && ctest --test-dir build-linux --output-on-failure

# 5. Android NDK Cross-Compile for Termux arm64-v8a
cmake -S termux-waycomp -B build-android-arm64 \
  -DCMAKE_TOOLCHAIN_FILE="$ANDROID_HOME/ndk/26.3.11579264/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29 -DCMAKE_BUILD_TYPE=Release && \
cmake --build build-android-arm64 --parallel

# 6. Android APK Build (requires Java 17, Gradle 8.7+, Android SDK 34, NDK 26.3.11579264)
cd android && gradle assembleDebug --no-daemon

# 7. Web Workbench Tests, Lint & Build
npx --yes tsx --test src/data/waycompModel.test.ts && npm run lint && npm run build
```

## 7. CI Workflow (`.github/workflows/ci.yml`)
Every `push` (any branch), `pull_request`, or `workflow_dispatch` executes 4 jobs and uploads artifacts:
- `c11-core-sanitizers` -> runs ASan/UBSan/TSan + `wayland-protocols` Linux CMake build, uploads `termux-waycomp-linux-x86_64`
- `termux-arm64-ndk` -> uploads `termux-waycomp-android-arm64`
- `android-apk-ndk` -> uploads `TermuxWaycomp-debug-apk` (`app-debug.apk`)
- `workbench-web` -> runs TS tests, `tsc --noEmit`, and `vite build`
