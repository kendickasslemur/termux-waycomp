export type ArchitectureLayerId =
  | 'android-surface'
  | 'ipc-bridge'
  | 'termux-host'
  | 'proot-compositor';

export interface ArchitectureNode {
  id: ArchitectureLayerId;
  title: string;
  tier: string;
  license: string;
  summary: string;
  responsibilities: string[];
  selectedDecision: string;
  rejectedAlternatives: string[];
  sourceFiles: string[];
}

export interface HardwareProfile {
  id: 'k20pro-android10' | 'generic-android14' | 'restricted-no-gpu';
  label: string;
  soc: string;
  gpu: string;
  androidVersion: string;
  kernelVersion: string;
  kgslAvailable: boolean;
  renderD128Available: boolean;
  dmabufImportWorks: boolean;
  ahbSupported: boolean;
  asurfaceControlAvailable: boolean;
  refreshHz: number;
  resolution: string;
}

export interface SimulationInputs {
  profileId: HardwareProfile['id'];
  prootEnabled: boolean;
  dmabufEnabled: boolean;
  explicitSyncEnabled: boolean;
  allowShmFallback: boolean;
  allowSoftwareRenderer: boolean;
  damageOptimization: boolean;
}

export interface SimulationResult {
  status: 'hardware-zero-copy' | 'hardware-gpu-blit' | 'shm-explicit-fallback' | 'software-explicit' | 'blocked-no-gpu';
  backendName: string;
  cpuCopiesPerFrame: number;
  gpuCopiesPerFrame: number;
  estimatedFrameTimeUs: number;
  estimatedPresentLatencyUs: number;
  residentMemoryMb: number;
  syncPrimitive: string;
  explanation: string;
  warnings: string[];
}

export type ProtocolScope = 'parent-host' | 'nested-client' | 'both';
export type ProtocolPriority = 'P0' | 'P1' | 'P2' | 'Nested';
export type ProtocolState = 'Implemented' | 'Planned' | 'Delegated to Nested';

export interface WaylandProtocolEntry {
  name: string;
  version: string;
  scope: ProtocolScope;
  priority: ProtocolPriority;
  state: ProtocolState;
  purpose: string;
  androidMechanism: string;
}

export interface CompositorEntry {
  name: string;
  ecosystem: 'wlroots' | 'Aquamarine';
  backend: string;
  upstreamVersions: string;
  license: string;
  rendererPath: string;
  tier: 'Tier 1' | 'Tier 2';
  notes: string;
}

export interface RoadmapPhase {
  phase: number;
  title: string;
  status: 'Completed' | 'In Progress' | 'Planned';
  deliverable: string;
  verificationGate: string;
}

export const ARCHITECTURE_NODES: ArchitectureNode[] = [
  {
    id: 'android-surface',
    title: 'Termux:Waycomp Android Host',
    tier: 'Tier 1 · Android APK (API 29+, NDK)',
    license: 'Apache-2.0',
    summary:
      'Native SurfaceView + ASurfaceControl presenter receiving pooled AHardwareBuffer handles and explicit sync fences over AF_UNIX.',
    responsibilities: [
      'Own SurfaceView and child ASurfaceControl layer inside SurfaceFlinger',
      'Present buffers atomically via ASurfaceTransaction_setBuffer + acquireFenceFd',
      'Drive frame pacing from Android Choreographer.FrameCallback',
      'Capture multi-touch, mouse, relative pointer (API 26+), keyboard scan codes, and clipboard',
    ],
    selectedDecision: 'ASurfaceControl + ASurfaceTransaction (API 29+) with AHardwareBuffer caching.',
    rejectedAlternatives: [
      'CPU Canvas.drawBitmap() — introduces high CPU bandwidth copy per frame',
      'Legacy ANativeWindow_lock() — forces synchronous CPU pixel staging',
    ],
    sourceFiles: [
      'android/app/src/main/cpp/ahb_presenter.cpp',
      'android/app/src/main/cpp/waycomp_jni.cpp',
      'android/app/src/main/java/com/termux/waycomp/WaycompSurfaceView.java',
    ],
  },
  {
    id: 'ipc-bridge',
    title: 'AF_UNIX + SCM_RIGHTS Wire Bridge',
    tier: 'Transport · Binary IPC + FD Passing',
    license: 'MIT',
    summary:
      'Packed binary framing protocol passing AHardwareBuffer handles, sync_file fences, damage rects, output metrics, and input events.',
    responsibilities: [
      'Transfer AHardwareBuffer handles once per swapchain slot via AHardwareBuffer_sendHandleToUnixSocket',
      'Send per-frame acquireFenceFd and bounded damage_rects[16] with zero pixel payloads',
      'Deliver Android vsync ticks, display density scale, and input events sub-millisecond',
    ],
    selectedDecision: 'AF_UNIX SEQPACKET/STREAM with SCM_RIGHTS ancillary FD control messages.',
    rejectedAlternatives: [
      'TCP localhost sockets — cannot pass kernel dma-buf, sync_file, or AHardwareBuffer FDs',
      'Android Binder AIDL from proot — inaccessible directly from glibc proot processes',
    ],
    sourceFiles: [
      'termux-waycomp/include/waycomp_ipc.h',
      'termux-waycomp/src/ipc_wire.c',
      'termux-waycomp/tests/test_core.c',
    ],
  },
  {
    id: 'termux-host',
    title: 'termux-waycompd Native Parent Server',
    tier: 'Tier 2 · Termux NDK ABI (Outside proot)',
    license: 'MIT',
    summary:
      'Runs in native Termux Android ABI so it can link libandroid.so + libvulkan.so, hosting the parent Wayland socket (wayland-host-0).',
    responsibilities: [
      'Expose parent Wayland globals (wl_compositor, wl_shm, wl_seat, wl_output, xdg_wm_base, zwp_linux_dmabuf_v1)',
      'Import proot Turnip dma-buf FDs via VK_EXT_external_memory_dma_buf and GPU-blit into pooled AHardwareBuffers',
      'Probe real /dev/kgsl-3d0 & /dev/dri/renderD128 capabilities without fabricating DRM KMS master',
      'Maintain atomic diagnostic counters (CPU copies, GPU copies, import failures, frame times)',
    ],
    selectedDecision: 'Separate native Termux daemon outside proot + Vulkan GPU-to-AHB bridge.',
    rejectedAlternatives: [
      'Running parent host inside proot glibc — glibc cannot link Android NDK libandroid.so AHB symbols',
      'Silent llvmpipe software fallback — explicitly prohibited; fails loudly unless configured',
    ],
    sourceFiles: [
      'termux-waycomp/src/waycomp_host.c',
      'termux-waycomp/src/vk_ahb_bridge.c',
      'termux-waycomp/src/drm_virt.c',
      'termux-waycomp/src/cli/waycomp_ctl.c',
    ],
  },
  {
    id: 'proot-compositor',
    title: 'proot Linux Desktop Compositor',
    tier: 'Tier 3 · Arch Linux ARM proot-distro',
    license: 'Upstream (MIT / GPL-3.0 / BSD-3-Clause)',
    summary:
      'Unmodified Sway, Labwc, SwayFX, MangoWC, Wayfire, or Hyprland running on its nested Wayland backend and serving Linux apps on wayland-1.',
    responsibilities: [
      'Connect upstream to bind-mounted wayland-host-0 via wlr_wl_backend or Aquamarine CWaylandBackend',
      'Render desktop scene using Mesa Turnip Vulkan (/dev/kgsl-3d0) or Zink GLES2-over-Turnip',
      'Serve client-facing Wayland protocols (layer-shell, screencopy, xdg-shell) to Linux apps on wayland-1',
    ],
    selectedDecision: 'Nested Wayland backend with isolated parent vs client socket boundary.',
    rejectedAlternatives: [
      'Faking /dev/dri/card0 via LD_PRELOAD — breaks GBM, atomic KMS, and libseat assumptions',
      'Maintaining custom forks of 6 separate compositors — unsustainable ABI churn across wlroots 0.17–0.20',
    ],
    sourceFiles: [
      'termux-waycomp/scripts/termux-waycomp-proot-env.sh',
      'docs/COMPOSITOR_MATRIX.md',
      'docs/PROTOCOL_MATRIX.md',
    ],
  },
];

export const HARDWARE_PROFILES: HardwareProfile[] = [
  {
    id: 'k20pro-android10',
    label: 'Redmi K20 Pro · Snapdragon 855 / Adreno 640',
    soc: 'Qualcomm SM8150',
    gpu: 'Adreno 640 (Mesa Turnip 1.3 via KGSL)',
    androidVersion: 'Android 10 (API 29 · MIUI 12.0.6)',
    kernelVersion: 'Linux 4.14 (Non-Root)',
    kgslAvailable: true,
    renderD128Available: false,
    dmabufImportWorks: true,
    ahbSupported: true,
    asurfaceControlAvailable: true,
    refreshHz: 60,
    resolution: '1080 × 2340',
  },
  {
    id: 'generic-android14',
    label: 'Modern Snapdragon / Mali · Android 14 (API 34)',
    soc: 'Snapdragon 8 Gen 2 / Dimensity',
    gpu: 'Adreno 740 (Turnip) / Vulkan 1.3 Vendor ICD',
    androidVersion: 'Android 14 (API 34)',
    kernelVersion: 'Linux 5.15 GKI (DMA-BUF Heaps)',
    kgslAvailable: true,
    renderD128Available: false,
    dmabufImportWorks: true,
    ahbSupported: true,
    asurfaceControlAvailable: true,
    refreshHz: 120,
    resolution: '1440 × 3200',
  },
  {
    id: 'restricted-no-gpu',
    label: 'Restricted Sandbox / No Writable GPU Node',
    soc: 'Generic Virtual / Locked SELinux',
    gpu: 'None (/dev/kgsl-3d0 & renderD128 blocked)',
    androidVersion: 'Android 10+ / Containerized',
    kernelVersion: 'Restricted',
    kgslAvailable: false,
    renderD128Available: false,
    dmabufImportWorks: false,
    ahbSupported: false,
    asurfaceControlAvailable: true,
    refreshHz: 60,
    resolution: '1080 × 1920',
  },
];

export function evaluateGraphicsPipeline(
  profile: HardwareProfile,
  inputs: SimulationInputs
): SimulationResult {
  const warnings: string[] = [];

  if (!profile.renderD128Available) {
    warnings.push('/dev/dri/renderD128 is restricted or absent; virtual DRM capability probe disables raw KMS master.');
  }

  if (!profile.kgslAvailable && !profile.renderD128Available) {
    if (!inputs.allowSoftwareRenderer) {
      return {
        status: 'blocked-no-gpu',
        backendName: 'UNINITIALIZED (ERR_NO_HARDWARE_GPU)',
        cpuCopiesPerFrame: 0,
        gpuCopiesPerFrame: 0,
        estimatedFrameTimeUs: 0,
        estimatedPresentLatencyUs: 0,
        residentMemoryMb: 0,
        syncPrimitive: 'None (Halted before silent fallback)',
        explanation:
          'No writable hardware GPU node detected. Per engineering policy, termux-waycomp refuses silent llvmpipe fallback unless WAYCOMP_ALLOW_SW_RENDER=1 is explicitly enabled.',
        warnings,
      };
    }

    return {
      status: 'software-explicit',
      backendName: 'SW_EXPLICIT_FALLBACK (llvmpipe + wl_shm)',
      cpuCopiesPerFrame: 2,
      gpuCopiesPerFrame: 0,
      estimatedFrameTimeUs: 41200,
      estimatedPresentLatencyUs: 24500,
      residentMemoryMb: 48,
      syncPrimitive: 'CPU Fence Wait',
      explanation:
        'Explicit software fallback enabled via WAYCOMP_ALLOW_SW_RENDER=1. Frames are rasterized on CPU and copied into shared memory.',
      warnings: [...warnings, 'Software rendering active explicitly; expect high CPU load and >16.6ms frame times.'],
    };
  }

  // Hardware GPU present:
  const baseFrameUs = Math.round(1_000_000 / profile.refreshHz);
  const damageFactor = inputs.damageOptimization ? 0.85 : 1.0;

  if (!inputs.prootEnabled && profile.ahbSupported && inputs.dmabufEnabled) {
    return {
      status: 'hardware-zero-copy',
      backendName: 'AHB_DIRECT (Zero-Copy Native NDK)',
      cpuCopiesPerFrame: 0,
      gpuCopiesPerFrame: 0,
      estimatedFrameTimeUs: baseFrameUs,
      estimatedPresentLatencyUs: Math.round(2800 * damageFactor + (inputs.explicitSyncEnabled ? 0 : 1800)),
      residentMemoryMb: 36,
      syncPrimitive: inputs.explicitSyncEnabled
        ? 'VK_KHR_external_semaphore_fd (SYNC_FD) -> ASurfaceTransaction'
        : 'Implicit Queue Sync (Higher Jitter)',
      explanation:
        'Native Termux client allocates AHardwareBuffer directly and sends the handle once over AF_UNIX. SurfaceFlinger consumes the buffer directly with 0 CPU and 0 GPU copies.',
      warnings: inputs.explicitSyncEnabled
        ? warnings
        : [...warnings, 'Explicit sync disabled: frame release stalls may cause periodic micro-stutter.'],
    };
  }

  if (inputs.dmabufEnabled && profile.dmabufImportWorks) {
    return {
      status: 'hardware-gpu-blit',
      backendName: 'DMABUF_VK_BLIT_AHB (Turnip -> Pooled AHB)',
      cpuCopiesPerFrame: 0,
      gpuCopiesPerFrame: 1,
      estimatedFrameTimeUs: baseFrameUs,
      estimatedPresentLatencyUs: Math.round(4100 * damageFactor + (inputs.explicitSyncEnabled ? 0 : 2100)),
      residentMemoryMb: 54,
      syncPrimitive: inputs.explicitSyncEnabled
        ? 'zwp_linux_explicit_synchronization_v1 -> SYNC_FD -> ASurfaceTransaction'
        : 'Implicit Fence Synchronization',
      explanation:
        'proot compositor renders on Adreno GPU via Turnip and submits zwp_linux_dmabuf_v1 FDs. termux-waycompd imports the dma-buf via VK_EXT_external_memory_dma_buf and executes a damage-clipped GPU blit into a SurfaceFlinger-compatible AHardwareBuffer.',
      warnings: inputs.explicitSyncEnabled
        ? warnings
        : [...warnings, 'Enable explicit sync to eliminate implicit driver wait overhead on Adreno 640.'],
    };
  }

  if (inputs.allowShmFallback) {
    return {
      status: 'shm-explicit-fallback',
      backendName: 'SHM_VK_STAGING (wl_shm -> Vulkan Staging)',
      cpuCopiesPerFrame: 1,
      gpuCopiesPerFrame: 1,
      estimatedFrameTimeUs: Math.round(baseFrameUs * 1.15),
      estimatedPresentLatencyUs: Math.round(9800 * damageFactor),
      residentMemoryMb: 64,
      syncPrimitive: 'wl_buffer.release + Vulkan Staging Upload',
      explanation:
        'DMA-BUF disabled; compositor submits wl_shm memfd buffers which termux-waycompd uploads via Vulkan staging buffer into AHardwareBuffer. Functional but incurs 1 CPU copy.',
      warnings: [...warnings, 'Zero-copy DMA-BUF path is disabled; 1 CPU pixel copy occurs per committed frame.'],
    };
  }

  return {
    status: 'blocked-no-gpu',
    backendName: 'BLOCKED (DMA-BUF Disabled, SHM Fallback Off)',
    cpuCopiesPerFrame: 0,
    gpuCopiesPerFrame: 0,
    estimatedFrameTimeUs: 0,
    estimatedPresentLatencyUs: 0,
    residentMemoryMb: 0,
    syncPrimitive: 'None',
    explanation:
      'Both DMA-BUF import and explicit SHM fallback are disabled. Enable DMA-BUF or explicitly allow SHM fallback.',
    warnings,
  };
}

export const WAYLAND_PROTOCOLS: WaylandProtocolEntry[] = [
  {
    name: 'wl_compositor',
    version: 'v5 / v6',
    scope: 'parent-host',
    priority: 'P0',
    state: 'Implemented',
    purpose: 'Core surface creation, damage_buffer tracking, and atomic commits.',
    androidMechanism: 'Per-surface damage ring forwarded to ASurfaceTransaction_setDamageRegion.',
  },
  {
    name: 'wl_shm',
    version: 'v1',
    scope: 'parent-host',
    priority: 'P0',
    state: 'Implemented',
    purpose: 'Shared memory pixel buffers (memfd / ashmem fallback) for cursors and fallback clients.',
    androidMechanism: 'memfd_create (PROT_READ|PROT_WRITE) uploaded via Vulkan staging buffer.',
  },
  {
    name: 'wl_output',
    version: 'v4',
    scope: 'parent-host',
    priority: 'P0',
    state: 'Implemented',
    purpose: 'Communicates physical dimensions, resolution, refresh rate, and rotation transform.',
    androidMechanism: 'Driven by Android DisplayMetrics + SurfaceHolder.surfaceChanged.',
  },
  {
    name: 'wl_seat',
    version: 'v8',
    scope: 'parent-host',
    priority: 'P0',
    state: 'Implemented',
    purpose: 'Forwards keyboard, pointer, and multi-touch input events to the nested compositor.',
    androidMechanism: 'MotionEvent / KeyEvent / evdev scancodes over AF_UNIX IPC.',
  },
  {
    name: 'xdg_wm_base',
    version: 'v5',
    scope: 'parent-host',
    priority: 'P0',
    state: 'Implemented',
    purpose: 'Hosts the nested compositor output as a fullscreen configured xdg_toplevel.',
    androidMechanism: 'Tracks configure/ack_configure synced to SurfaceView geometry.',
  },
  {
    name: 'zwp_linux_dmabuf_v1',
    version: 'v4',
    scope: 'parent-host',
    priority: 'P0',
    state: 'Implemented',
    purpose: 'Zero-copy GPU buffer submission from Turnip inside proot.',
    androidMechanism: 'VK_EXT_external_memory_dma_buf import -> GPU blit -> AHardwareBuffer.',
  },
  {
    name: 'zwp_linux_explicit_synchronization_v1',
    version: 'v1 / v2',
    scope: 'parent-host',
    priority: 'P1',
    state: 'Implemented',
    purpose: 'Per-commit acquire/release sync fence FDs preventing GPU/SurfaceFlinger tearing.',
    androidMechanism: 'Maps acquire_fence to ASurfaceTransaction_setBuffer fenceFd & release fence back.',
  },
  {
    name: 'linux-drm-syncobj-v1',
    version: 'v1',
    scope: 'parent-host',
    priority: 'P1',
    state: 'Planned',
    purpose: 'Explicit timeline syncobj protocol used by wlroots 0.18+ and Hyprland.',
    androidMechanism: 'Advertised only if kernel sync_file timeline support is verified.',
  },
  {
    name: 'wp_presentation',
    version: 'v1',
    scope: 'parent-host',
    priority: 'P1',
    state: 'Implemented',
    purpose: 'Accurate frame presentation timestamps and refresh interval feedback.',
    androidMechanism: 'Choreographer frameTimeNanos + ASurfaceTransaction_setOnComplete latch timestamps.',
  },
  {
    name: 'wp_viewporter & wp_fractional_scale_v1',
    version: 'v1 / v1',
    scope: 'parent-host',
    priority: 'P1',
    state: 'Implemented',
    purpose: 'Sub-integer HiDPI scaling on 1080p–1440p Android displays.',
    androidMechanism: 'Computes scale_120 from Android DisplayMetrics.density.',
  },
  {
    name: 'zwp_relative_pointer_v1 & pointer_constraints_v1',
    version: 'v1 / v1',
    scope: 'parent-host',
    priority: 'P1',
    state: 'Implemented',
    purpose: 'Unbounded relative mouse motion and pointer lock for desktop WMs and 3D apps.',
    androidMechanism: 'Android View.requestPointerCapture() (API 26+).',
  },
  {
    name: 'wl_data_device & zwlr_data_control_v1',
    version: 'v3 / v2',
    scope: 'both',
    priority: 'P1',
    state: 'Planned',
    purpose: 'Bidirectional clipboard sync between Android ClipboardManager and Linux.',
    androidMechanism: 'WAYCOMP_MSG_CLIPBOARD_SET UTF-8 / MIME exchange.',
  },
  {
    name: 'zwlr_layer_shell_v1',
    version: 'v4',
    scope: 'nested-client',
    priority: 'Nested',
    state: 'Delegated to Nested',
    purpose: 'Panels (Waybar), notification daemons, wallpapers, and launchers.',
    androidMechanism: 'Implemented directly by Sway/Labwc/Hyprland on client socket wayland-1.',
  },
  {
    name: 'zwlr_screencopy_manager_v1',
    version: 'v3',
    scope: 'nested-client',
    priority: 'Nested',
    state: 'Delegated to Nested',
    purpose: 'Desktop screenshots (grim) and screen capture (wf-recorder).',
    androidMechanism: 'Implemented directly by nested compositor on wayland-1.',
  },
];

export const COMPOSITOR_MATRIX: CompositorEntry[] = [
  {
    name: 'Labwc',
    ecosystem: 'wlroots',
    backend: 'wlr_wl_backend',
    upstreamVersions: '0.7.x (wlr 0.17) · 0.8.x (wlr 0.18) · 0.9.x (wlr 0.19/0.20)',
    license: 'GPL-3.0',
    rendererPath: 'WLR_RENDERER=vulkan (Turnip) or gles2 (Zink)',
    tier: 'Tier 1',
    notes: 'Primary validation target. Minimal runtime dependencies; no systemd/logind needed in nested mode.',
  },
  {
    name: 'Sway',
    ecosystem: 'wlroots',
    backend: 'wlr_wl_backend',
    upstreamVersions: '1.9 (wlr 0.17) · 1.10 (wlr 0.18) · 1.11 (wlr 0.19)',
    license: 'MIT',
    rendererPath: 'WLR_RENDERER=vulkan (Turnip) or gles2 (Zink)',
    tier: 'Tier 1',
    notes: 'Requires writable XDG_RUNTIME_DIR inside proot for sway-ipc socket and wayland-1.',
  },
  {
    name: 'SwayFX',
    ecosystem: 'wlroots',
    backend: 'wlr_wl_backend + scenefx',
    upstreamVersions: '0.4.x (wlr 0.17 / scenefx 0.1) · 0.5.x (wlr 0.18 / scenefx 0.3)',
    license: 'MIT',
    rendererPath: 'WLR_RENDERER=gles2 (Zink over Turnip required by SceneFX)',
    tier: 'Tier 2',
    notes: 'SceneFX blur and rounded-corner shaders require GLES2; launcher enforces gles2+zink automatically.',
  },
  {
    name: 'MangoWC (mangowm)',
    ecosystem: 'wlroots',
    backend: 'wlr_wl_backend (dwl-derived)',
    upstreamVersions: 'Tracks wlroots 0.19 / 0.20',
    license: 'GPL-3.0',
    rendererPath: 'WLR_RENDERER=vulkan (Turnip) or gles2 (Zink)',
    tier: 'Tier 2',
    notes: 'Requires wlroots 0.19+ zwp_linux_dmabuf_v1 v4 format feedback compatibility.',
  },
  {
    name: 'Wayfire',
    ecosystem: 'wlroots',
    backend: 'wlr_wl_backend (C++ GLES2)',
    upstreamVersions: '0.8.x (wlr 0.17) · 0.9–0.10 (wlr 0.18) · 0.11 (wlr 0.19)',
    license: 'MIT',
    rendererPath: 'WLR_RENDERER=gles2 (Zink over Turnip)',
    tier: 'Tier 2',
    notes: 'Plugin effects rely heavily on GLES2 framebuffer attachments and explicit sync pacing.',
  },
  {
    name: 'Hyprland',
    ecosystem: 'Aquamarine',
    backend: 'CWaylandBackend',
    upstreamVersions: '0.42+ (aquamarine 0.4–0.8+)',
    license: 'BSD-3-Clause',
    rendererPath: 'GLES2 via Zink over Turnip (AQ_BACKEND=wayland)',
    tier: 'Tier 2',
    notes: 'Dedicated Phase 7 target. Requires xdg_wm_base, zxdg_decoration_manager_v1, and dmabuf v4 feedback.',
  },
];

export const ROADMAP_PHASES: RoadmapPhase[] = [
  {
    phase: 1,
    title: 'Research & Architecture',
    status: 'Completed',
    deliverable: 'Feasibility, component topology, graphics strategy, protocol/compositor matrices.',
    verificationGate: 'Architecture specs authored under docs/ with zero invented APIs.',
  },
  {
    phase: 2,
    title: 'Android Host (Termux:Waycomp)',
    status: 'In Progress',
    deliverable: 'SurfaceView + ASurfaceControl + Vulkan fallback + AHB IPC + evdev/touch capture.',
    verificationGate: 'Thread-safe NDK presenter authored; requires on-device Gradle/NDK build.',
  },
  {
    phase: 3,
    title: 'Termux Package & IPC Core',
    status: 'Completed',
    deliverable: 'waycomp_core C11 library, AF_UNIX SCM_RIGHTS framing, CLI (start/stop/status/doctor/logs/launch).',
    verificationGate: 'C11 unit tests compiled and passing under ASan, UBSan, and TSan.',
  },
  {
    phase: 4,
    title: 'First Nested Compositor',
    status: 'In Progress',
    deliverable: 'Surface double-buffering, xdg configure/ack, AHB pool, and parent Wayland display loop.',
    verificationGate: 'State machine tested locally; requires Termux wayland-server build on device.',
  },
  {
    phase: 5,
    title: 'wlroots Compatibility',
    status: 'In Progress',
    deliverable: 'Overflow-safe zwp_linux_dmabuf_v1 validator, format/modifier probe, and proot env launcher.',
    verificationGate: 'Plane/stride/overflow validator tested under UBSan; awaits on-device Labwc/Sway run.',
  },
  {
    phase: 6,
    title: 'GPU Zero-Copy Optimization',
    status: 'In Progress',
    deliverable: 'Vulkan DMA-BUF -> AHB slot pool bridge + explicit SYNC_FD plumbing + atomic diag counters.',
    verificationGate: 'TSan concurrency tests passing; awaits Adreno 640 hardware frame-time benchmark.',
  },
  {
    phase: 7,
    title: 'Hyprland / Aquamarine',
    status: 'In Progress',
    deliverable: 'CWaylandBackend launch preset (AQ_BACKEND=wayland, AQ_NO_MODIFIERS, Zink+Turnip) & guide.',
    verificationGate: 'Launch profile & protocol requirements documented; awaits physical device test.',
  },
  {
    phase: 8,
    title: 'Broader Compositor Coverage',
    status: 'In Progress',
    deliverable: 'Per-compositor renderer routing for Labwc, Sway, SwayFX, MangoWC, Wayfire, Hyprland.',
    verificationGate: 'Launcher routing authored; requires physical Redmi K20 Pro smoke test.',
  },
  {
    phase: 9,
    title: 'Release & Packaging',
    status: 'Completed',
    deliverable: 'CI workflows (ASan/UBSan/TSan/NDK/Web), Termux build.sh, INSTALL.md, HYPRLAND_GUIDE.md.',
    verificationGate: 'Packaging recipes, CI pipeline, and docs authored and audited.',
  },
];
