import React, { useState } from 'react';
import { ArrowDown, ArrowUp, CheckCircle2, AlertTriangle } from 'lucide-react';
import {
  ARCHITECTURE_NODES,
  ArchitectureLayerId,
} from '../data/waycompModel';
import { WorkbenchTab } from './SidebarNav';

interface OverviewViewProps {
  onOpenSourceFile: (filePath: string) => void;
  onNavigateTab: (tab: WorkbenchTab) => void;
}

export const OverviewView: React.FC<OverviewViewProps> = ({
  onOpenSourceFile,
  onNavigateTab,
}) => {
  const [selectedId, setSelectedId] = useState<ArchitectureLayerId>('termux-host');
  const selectedNode =
    ARCHITECTURE_NODES.find((n) => n.id === selectedId) ?? ARCHITECTURE_NODES[0];

  return (
    <div className="space-y-8">
      {/* Executive Feasibility Banner */}
      <section className="bg-white border border-slate-200 rounded-lg p-6">
        <div className="flex flex-col lg:flex-row lg:items-start lg:justify-between gap-6">
          <div className="max-w-2xl">
            <h1 className="text-2xl font-semibold tracking-tight text-slate-900 text-balance">
              Hardware-Accelerated Wayland Host for Non-Root Android &amp; Termux PRoot
            </h1>
            <p className="mt-2.5 text-sm leading-relaxed text-slate-600">
              Targeting Qualcomm Snapdragon 855 (Adreno 640 / Android 10 / Kernel 4.14) and modern
              Android devices without root, custom kernels, or KVM. Uses a split host-bridge model:
              native Termux parent Wayland server linked to Android NDK{' '}
              <code className="text-xs bg-slate-100 px-1 py-0.5 rounded">AHardwareBuffer</code> +{' '}
              <code className="text-xs bg-slate-100 px-1 py-0.5 rounded">ASurfaceControl</code>,
              hosting unmodified wlroots and Aquamarine compositors via nested Wayland backends.
            </p>
          </div>
          <div className="grid grid-cols-2 sm:grid-cols-4 lg:grid-cols-2 gap-4 shrink-0 border-t lg:border-t-0 lg:border-l border-slate-200 pt-4 lg:pt-0 lg:pl-6">
            <div>
              <div className="text-xs text-slate-500">Reference SoC</div>
              <div className="text-sm font-semibold text-slate-900 font-mono mt-0.5">
                SM8150 · Adreno 640
              </div>
            </div>
            <div>
              <div className="text-xs text-slate-500">Min Android API</div>
              <div className="text-sm font-semibold text-slate-900 font-mono mt-0.5">
                API 29 (Android 10)
              </div>
            </div>
            <div>
              <div className="text-xs text-slate-500">GPU Driver Path</div>
              <div className="text-sm font-semibold text-emerald-700 font-mono mt-0.5">
                Turnip KGSL (Vk 1.3)
              </div>
            </div>
            <div>
              <div className="text-xs text-slate-500">Root / DRM Master</div>
              <div className="text-sm font-semibold text-amber-700 font-mono mt-0.5">
                None Required
              </div>
            </div>
          </div>
        </div>
      </section>

      {/* Interactive Component Topology + Inspector */}
      <section aria-labelledby="topology-heading">
        <div className="flex flex-wrap items-baseline justify-between gap-2 mb-3">
          <h2 id="topology-heading" className="text-lg font-semibold text-slate-900">
            01. Split Host-Bridge Architecture &amp; Decision Inspector
          </h2>
          <span className="text-xs text-slate-500">
            Select any layer to inspect responsibilities, rejected alternatives, and source files
          </span>
        </div>

        <div className="grid grid-cols-1 lg:grid-cols-12 gap-6 items-start">
          {/* Left: Vertical Communication Stack (flat single-elevation buttons directly on canvas) */}
          <div className="lg:col-span-5 space-y-2.5">
            {ARCHITECTURE_NODES.map((node, index) => {
              const active = node.id === selectedId;
              return (
                <React.Fragment key={node.id}>
                  <button
                    type="button"
                    onClick={() => setSelectedId(node.id)}
                    aria-pressed={active}
                    className={`w-full text-left p-4 rounded-lg border transition-colors ${
                      active
                        ? 'border-blue-600 bg-blue-50/80'
                        : 'border-slate-200 bg-white hover:bg-slate-50'
                    }`}
                  >
                    <div className="flex items-center justify-between gap-3">
                      <span className="text-xs font-medium text-slate-500 truncate">{node.tier}</span>
                      <span className="text-xs font-mono text-slate-500 whitespace-nowrap shrink-0">
                        {node.license.startsWith('Upstream') ? 'Mixed OSS' : node.license}
                      </span>
                    </div>
                    <div className="mt-1 text-sm font-semibold text-slate-900">{node.title}</div>
                    <p className="mt-1 text-xs text-slate-600 line-clamp-2">{node.summary}</p>
                  </button>

                  {index < ARCHITECTURE_NODES.length - 1 && (
                    <div className="flex items-center justify-center gap-2 text-xs text-slate-400 py-0.5">
                      <ArrowUp className="w-3.5 h-3.5 shrink-0" />
                      <span className="font-mono truncate">
                        {index === 0
                          ? 'AF_UNIX + SCM_RIGHTS (AHB / Fence / Input)'
                          : index === 1
                          ? 'Native NDK ABI Boundary'
                          : '$XDG_RUNTIME_DIR/wayland-host-0'}
                      </span>
                      <ArrowDown className="w-3.5 h-3.5 shrink-0" />
                    </div>
                  )}
                </React.Fragment>
              );
            })}
          </div>

          {/* Right: Selected Layer Detail */}
          <div className="lg:col-span-7 bg-white border border-slate-200 rounded-lg p-6 space-y-5">
            <div>
              <div className="text-xs text-slate-500">
                {selectedNode.tier} · License: {selectedNode.license}
              </div>
              <h3 className="text-lg font-semibold text-slate-900 mt-1">{selectedNode.title}</h3>
              <p className="text-sm text-slate-600 mt-1.5">{selectedNode.summary}</p>
            </div>

            <div className="border-t border-slate-200 pt-4">
              <div className="text-xs font-semibold text-slate-700 mb-2">
                Core Engineering Responsibilities
              </div>
              <ul className="space-y-1.5 text-sm text-slate-600 list-disc pl-5">
                {selectedNode.responsibilities.map((item) => (
                  <li key={item}>{item}</li>
                ))}
              </ul>
            </div>

            <div className="border-t border-slate-200 pt-4 grid grid-cols-1 md:grid-cols-2 gap-4">
              <div>
                <div className="flex items-center gap-1.5 text-xs font-semibold text-emerald-700 mb-1.5">
                  <CheckCircle2 className="w-3.5 h-3.5 shrink-0" />
                  <span>Selected Design</span>
                </div>
                <p className="text-xs text-slate-700 leading-relaxed">
                  {selectedNode.selectedDecision}
                </p>
              </div>
              <div>
                <div className="flex items-center gap-1.5 text-xs font-semibold text-amber-700 mb-1.5">
                  <AlertTriangle className="w-3.5 h-3.5 shrink-0" />
                  <span>Rejected Alternatives</span>
                </div>
                <ul className="space-y-1 text-xs text-slate-600 list-disc pl-4">
                  {selectedNode.rejectedAlternatives.map((alt) => (
                    <li key={alt}>{alt}</li>
                  ))}
                </ul>
              </div>
            </div>

            <div className="border-t border-slate-200 pt-4">
              <div className="text-xs font-semibold text-slate-700 mb-2">
                Implemented Repository Artifacts
              </div>
              <div className="flex flex-wrap gap-2">
                {selectedNode.sourceFiles.map((file) => (
                  <button
                    key={file}
                    type="button"
                    onClick={() => onOpenSourceFile(file)}
                    className="px-3 py-1.5 text-xs font-mono bg-slate-100 hover:bg-blue-50 hover:text-blue-800 text-slate-700 rounded-md transition-colors whitespace-nowrap shrink-0"
                  >
                    {file}
                  </button>
                ))}
              </div>
            </div>
          </div>
        </div>
      </section>

      {/* Fundamental Kernel Limitations & Honest Alternatives */}
      <section className="bg-white border border-slate-200 rounded-lg p-6">
        <div className="flex flex-wrap items-center justify-between gap-4 mb-4">
          <h2 className="text-lg font-semibold text-slate-900">
            02. Non-Root Kernel Boundaries &amp; Milestone 1 Target
          </h2>
          <button
            type="button"
            onClick={() => onNavigateTab('graphics')}
            className="px-3.5 py-2 text-xs font-medium bg-blue-700 text-white rounded-lg hover:bg-blue-800 transition-colors whitespace-nowrap shrink-0"
          >
            Simulate GPU Pipeline
          </button>
        </div>

        <div className="overflow-x-auto">
          <table className="w-full text-left border-collapse text-sm">
            <thead>
              <tr className="border-b border-slate-200 text-xs text-slate-500">
                <th className="py-2.5 pr-4 font-medium">Subsystem</th>
                <th className="py-2.5 pr-4 font-medium">Android 10 Non-Root Reality</th>
                <th className="py-2.5 font-medium">Honest Engineering Resolution</th>
              </tr>
            </thead>
            <tbody className="divide-y divide-slate-100 text-slate-700">
              <tr>
                <td className="py-3 pr-4 font-medium text-slate-900 whitespace-nowrap">
                  DRM / KMS (/dev/dri/card0)
                </td>
                <td className="py-3 pr-4">
                  SurfaceFlinger owns display controller; unprivileged DRM master &amp; hardware planes unavailable.
                </td>
                <td className="py-3">
                  Do not spoof <code className="font-mono text-xs">/dev/dri/card0</code>. Run nested Wayland backends and advertise only real virtual caps.
                </td>
              </tr>
              <tr>
                <td className="py-3 pr-4 font-medium text-slate-900 whitespace-nowrap">
                  Adreno 640 (/dev/kgsl-3d0)
                </td>
                <td className="py-3 pr-4">
                  Writable by Termux &amp; proot; Turnip 1.3 KGSL backend works, but raw KGSL FDs lack gralloc private metadata.
                </td>
                <td className="py-3">
                  Import proot <code className="font-mono text-xs">dma-buf</code> FDs into native <code className="font-mono text-xs">termux-waycompd</code> via Vulkan and GPU-blit into pooled <code className="font-mono text-xs">AHardwareBuffer</code>.
                </td>
              </tr>
              <tr>
                <td className="py-3 pr-4 font-medium text-slate-900 whitespace-nowrap">
                  Milestone 1 Verification Gate
                </td>
                <td className="py-3 pr-4">
                  First vertical slice proving real Linux desktop composition on physical device.
                </td>
                <td className="py-3">
                  <code className="font-mono text-xs">labwc</code> + <code className="font-mono text-xs">foot</code> running inside Arch ARM proot at 60 Hz with <code className="font-mono text-xs">cpu_copies_per_frame == 0</code>.
                </td>
              </tr>
            </tbody>
          </table>
        </div>
      </section>
    </div>
  );
};
