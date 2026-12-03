import React, { useMemo, useState } from 'react';
import { COMPOSITOR_MATRIX, ROADMAP_PHASES } from '../data/waycompModel';

export const CompositorsRoadmapView: React.FC = () => {
  const [ecoFilter, setEcoFilter] = useState<'all' | 'wlroots' | 'Aquamarine'>('all');

  const compositors = useMemo(() => {
    if (ecoFilter === 'all') return COMPOSITOR_MATRIX;
    return COMPOSITOR_MATRIX.filter((c) => c.ecosystem === ecoFilter);
  }, [ecoFilter]);

  return (
    <div className="space-y-8">
      {/* Compositor Compatibility Matrix */}
      <section className="bg-white border border-slate-200 rounded-lg p-6 space-y-4">
        <div className="flex flex-col sm:flex-row sm:items-center justify-between gap-3">
          <div>
            <h1 className="text-xl font-semibold text-slate-900">
              Compositor Compatibility Matrix &amp; Backend Strategy
            </h1>
            <p className="mt-1 text-sm text-slate-600">
              Shared nested Wayland infrastructure supports upstream wlroots 0.17–0.20 compositors
              and Hyprland&apos;s Aquamarine backend without compositor forks.
            </p>
          </div>

          <div className="flex items-center gap-1 p-1 bg-slate-100 rounded-lg self-start">
            {(['all', 'wlroots', 'Aquamarine'] as const).map((eco) => (
              <button
                key={eco}
                type="button"
                onClick={() => setEcoFilter(eco)}
                className={`px-3 py-1.5 text-xs font-medium rounded-md transition-colors whitespace-nowrap shrink-0 ${
                  ecoFilter === eco
                    ? 'bg-white text-slate-900 shadow-sm'
                    : 'text-slate-600 hover:text-slate-900'
                }`}
              >
                {eco === 'all' ? 'All Backends' : eco}
              </button>
            ))}
          </div>
        </div>

        <div className="overflow-x-auto border-t border-slate-200 pt-2">
          <table className="w-full text-left border-collapse text-sm" data-testid="compositor-table">
            <thead>
              <tr className="border-b border-slate-200 text-xs text-slate-500">
                <th className="py-2.5 pr-4 font-medium">Compositor</th>
                <th className="py-2.5 pr-4 font-medium">Backend / Ecosystem</th>
                <th className="py-2.5 pr-4 font-medium">Upstream Versions</th>
                <th className="py-2.5 pr-4 font-medium">License</th>
                <th className="py-2.5 pr-4 font-medium">Adreno 640 Renderer</th>
                <th className="py-2.5 font-medium">Integration Notes</th>
              </tr>
            </thead>
            <tbody className="divide-y divide-slate-100">
              {compositors.map((comp) => (
                <tr key={comp.name} className="hover:bg-slate-50/70">
                  <td className="py-3 pr-4 whitespace-nowrap">
                    <div className="font-semibold text-slate-900">{comp.name}</div>
                    <div className="text-xs text-slate-500">{comp.tier}</div>
                  </td>
                  <td className="py-3 pr-4 text-xs text-slate-700 font-mono whitespace-nowrap">
                    {comp.ecosystem} · {comp.backend}
                  </td>
                  <td className="py-3 pr-4 text-xs text-slate-600">{comp.upstreamVersions}</td>
                  <td className="py-3 pr-4 text-xs font-mono text-slate-700 whitespace-nowrap">
                    {comp.license}
                  </td>
                  <td className="py-3 pr-4 text-xs font-mono text-slate-800">{comp.rendererPath}</td>
                  <td className="py-3 text-xs text-slate-600 max-w-sm">{comp.notes}</td>
                </tr>
              ))}
            </tbody>
          </table>
        </div>
      </section>

      {/* Staged 9-Phase Engineering Roadmap */}
      <section className="bg-white border border-slate-200 rounded-lg p-6 space-y-4">
        <h2 className="text-lg font-semibold text-slate-900">
          Staged 9-Phase Implementation Roadmap
        </h2>
        <div className="overflow-x-auto">
          <table className="w-full text-left border-collapse text-sm">
            <thead>
              <tr className="border-b border-slate-200 text-xs text-slate-500">
                <th className="py-2.5 pr-4 font-medium">Phase</th>
                <th className="py-2.5 pr-4 font-medium">Status</th>
                <th className="py-2.5 pr-4 font-medium">Primary Deliverable</th>
                <th className="py-2.5 font-medium">Verification Gate</th>
              </tr>
            </thead>
            <tbody className="divide-y divide-slate-100">
              {ROADMAP_PHASES.map((p) => (
                <tr key={p.phase}>
                  <td className="py-3 pr-4 font-medium text-slate-900 whitespace-nowrap">
                    <span className="font-mono text-slate-500 mr-2">0{p.phase}.</span>
                    {p.title}
                  </td>
                  <td className="py-3 pr-4 text-xs whitespace-nowrap">
                    <span
                      className={
                        p.status === 'Completed'
                          ? 'text-emerald-700 font-semibold'
                          : p.status === 'In Progress'
                          ? 'text-blue-700 font-semibold'
                          : 'text-slate-500'
                      }
                    >
                      {p.status}
                    </span>
                  </td>
                  <td className="py-3 pr-4 text-xs text-slate-700">{p.deliverable}</td>
                  <td className="py-3 text-xs text-slate-600">{p.verificationGate}</td>
                </tr>
              ))}
            </tbody>
          </table>
        </div>
      </section>
    </div>
  );
};
