import React, { useMemo, useState } from 'react';
import {
  HARDWARE_PROFILES,
  SimulationInputs,
  evaluateGraphicsPipeline,
} from '../data/waycompModel';

export const GraphicsSimulatorView: React.FC = () => {
  const [inputs, setInputs] = useState<SimulationInputs>({
    profileId: 'k20pro-android10',
    prootEnabled: true,
    dmabufEnabled: true,
    explicitSyncEnabled: true,
    allowShmFallback: true,
    allowSoftwareRenderer: false,
    damageOptimization: true,
  });

  const profile =
    HARDWARE_PROFILES.find((p) => p.id === inputs.profileId) ?? HARDWARE_PROFILES[0];

  const result = useMemo(
    () => evaluateGraphicsPipeline(profile, inputs),
    [profile, inputs]
  );

  const statusTone =
    result.status === 'hardware-zero-copy' || result.status === 'hardware-gpu-blit'
      ? 'text-emerald-700'
      : result.status === 'shm-explicit-fallback' || result.status === 'software-explicit'
      ? 'text-amber-700'
      : 'text-red-700';

  return (
    <div className="space-y-6">
      <section className="bg-white border border-slate-200 rounded-lg p-6">
        <h1 className="text-xl font-semibold text-slate-900">
          Graphics, Buffer-Sharing &amp; Synchronization Simulator
        </h1>
        <p className="mt-1 text-sm text-slate-600">
          Models real buffer handoff invariants across Turnip KGSL, proot{' '}
          <code className="font-mono text-xs">zwp_linux_dmabuf_v1</code>, pooled{' '}
          <code className="font-mono text-xs">AHardwareBuffer</code>, and Android{' '}
          <code className="font-mono text-xs">ASurfaceTransaction</code>.
        </p>

        {/* Controls Grid */}
        <div className="mt-5 grid grid-cols-1 lg:grid-cols-12 gap-6 border-t border-slate-200 pt-5">
          <div className="lg:col-span-5 space-y-4">
            <div>
              <label
                htmlFor="hardware-profile-select"
                className="block text-xs font-semibold text-slate-700 mb-1.5"
              >
                Target Hardware &amp; Kernel Profile
              </label>
              <select
                id="hardware-profile-select"
                value={inputs.profileId}
                onChange={(e) =>
                  setInputs((prev) => ({
                    ...prev,
                    profileId: e.target.value as SimulationInputs['profileId'],
                  }))
                }
                className="w-full px-3 py-2 text-sm bg-white border border-slate-300 rounded-lg text-slate-900 focus:outline-none focus:ring-2 focus:ring-blue-600"
              >
                {HARDWARE_PROFILES.map((p) => (
                  <option key={p.id} value={p.id}>
                    {p.label}
                  </option>
                ))}
              </select>
            </div>

            <div className="text-xs text-slate-600 space-y-1.5 bg-slate-50 rounded-lg p-3.5">
              <div className="flex justify-between gap-2">
                <span className="text-slate-500">SoC / GPU</span>
                <span className="font-mono text-slate-900">{profile.soc}</span>
              </div>
              <div className="flex justify-between gap-2">
                <span className="text-slate-500">OS / Kernel</span>
                <span className="font-mono text-slate-900">{profile.kernelVersion}</span>
              </div>
              <div className="flex justify-between gap-2">
                <span className="text-slate-500">Panel</span>
                <span className="font-mono text-slate-900">
                  {profile.resolution} @ {profile.refreshHz} Hz
                </span>
              </div>
              <div className="flex justify-between gap-2">
                <span className="text-slate-500">/dev/kgsl-3d0</span>
                <span className="font-mono text-slate-900">
                  {profile.kgslAvailable ? 'writable' : 'blocked'}
                </span>
              </div>
              <div className="flex justify-between gap-2">
                <span className="text-slate-500">/dev/dri/renderD128</span>
                <span className="font-mono text-slate-900">
                  {profile.renderD128Available ? 'accessible' : 'restricted'}
                </span>
              </div>
            </div>
          </div>

          <div className="lg:col-span-7 grid grid-cols-1 sm:grid-cols-2 gap-3 content-start">
            {[
              {
                key: 'prootEnabled' as const,
                label: 'Run Compositor Inside proot-distro',
                hint: 'Requires Turnip dma-buf -> Vulkan AHB blit across container boundary',
              },
              {
                key: 'dmabufEnabled' as const,
                label: 'Enable zwp_linux_dmabuf_v1',
                hint: 'Zero-CPU-copy GPU buffer sharing via Turnip external memory',
              },
              {
                key: 'explicitSyncEnabled' as const,
                label: 'Explicit SYNC_FD Synchronization',
                hint: 'VK_KHR_external_semaphore_fd -> ASurfaceTransaction fenceFd',
              },
              {
                key: 'damageOptimization' as const,
                label: 'Damage-Rect Scissor Blit',
                hint: 'Limits GPU blit & SurfaceFlinger dirty regions to 16 rects',
              },
              {
                key: 'allowShmFallback' as const,
                label: 'Allow Explicit wl_shm Fallback',
                hint: 'Permits Vulkan staging upload if DMA-BUF is disabled',
              },
              {
                key: 'allowSoftwareRenderer' as const,
                label: 'WAYCOMP_ALLOW_SW_RENDER=1',
                hint: 'Explicit opt-in only; never enabled silently when GPU fails',
              },
            ].map((toggle) => (
              <label
                key={toggle.key}
                className="flex items-start gap-3 p-3 bg-slate-50/80 rounded-lg cursor-pointer hover:bg-slate-100/80 transition-colors"
              >
                <input
                  type="checkbox"
                  checked={inputs[toggle.key]}
                  onChange={(e) =>
                    setInputs((prev) => ({ ...prev, [toggle.key]: e.target.checked }))
                  }
                  className="mt-0.5 h-4 w-4 rounded border-slate-300 text-blue-700 focus:ring-blue-600"
                />
                <div className="min-w-0">
                  <div className="text-sm font-medium text-slate-900">{toggle.label}</div>
                  <div className="text-xs text-slate-500 mt-0.5">{toggle.hint}</div>
                </div>
              </label>
            ))}
          </div>
        </div>
      </section>

      {/* Diagnostic Telemetry Output */}
      <section className="bg-white border border-slate-200 rounded-lg p-6 space-y-5">
        <div className="flex flex-wrap items-baseline justify-between gap-2">
          <div>
            <div className="text-xs text-slate-500">Active Rendering Backend</div>
            <div className={`text-lg font-semibold font-mono mt-0.5 ${statusTone}`} data-testid="active-backend-name">
              {result.backendName}
            </div>
          </div>
          <div className="text-xs font-mono text-slate-600">
            Sync: {result.syncPrimitive}
          </div>
        </div>

        {/* Tabular Counters Strip */}
        <div className="grid grid-cols-2 sm:grid-cols-5 gap-4 border-t border-b border-slate-200 py-4">
          <div>
            <div className="text-xs text-slate-500">CPU Copies / Frame</div>
            <div className="text-2xl font-semibold font-mono text-slate-900 mt-1" data-testid="cpu-copies-metric">
              {result.cpuCopiesPerFrame}
            </div>
          </div>
          <div>
            <div className="text-xs text-slate-500">GPU Copies / Frame</div>
            <div className="text-2xl font-semibold font-mono text-slate-900 mt-1" data-testid="gpu-copies-metric">
              {result.gpuCopiesPerFrame}
            </div>
          </div>
          <div>
            <div className="text-xs text-slate-500">Frame Time</div>
            <div className="text-2xl font-semibold font-mono text-slate-900 mt-1">
              {(result.estimatedFrameTimeUs / 1000).toFixed(2)} ms
            </div>
          </div>
          <div>
            <div className="text-xs text-slate-500">Present Latency</div>
            <div className="text-2xl font-semibold font-mono text-slate-900 mt-1">
              {(result.estimatedPresentLatencyUs / 1000).toFixed(2)} ms
            </div>
          </div>
          <div>
            <div className="text-xs text-slate-500">Buffer Pool RAM</div>
            <div className="text-2xl font-semibold font-mono text-slate-900 mt-1">
              {result.residentMemoryMb} MB
            </div>
          </div>
        </div>

        <p className="text-sm text-slate-700 leading-relaxed">{result.explanation}</p>

        {result.warnings.length > 0 && (
          <div className="border-t border-slate-200 pt-4 space-y-1.5">
            <div className="text-xs font-semibold text-slate-700">
              Runtime &amp; Kernel Diagnostics
            </div>
            <ul className="text-xs text-slate-600 space-y-1 list-disc pl-4">
              {result.warnings.map((w) => (
                <li key={w}>{w}</li>
              ))}
            </ul>
          </div>
        )}
      </section>
    </div>
  );
};
