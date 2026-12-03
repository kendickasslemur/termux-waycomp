import React, { useMemo, useState } from 'react';
import { WAYLAND_PROTOCOLS, ProtocolScope } from '../data/waycompModel';

export const ProtocolMatrixView: React.FC = () => {
  const [scopeFilter, setScopeFilter] = useState<'all' | ProtocolScope>('all');
  const [query, setQuery] = useState('');

  const filtered = useMemo(() => {
    const q = query.trim().toLowerCase();
    return WAYLAND_PROTOCOLS.filter((p) => {
      if (scopeFilter !== 'all' && p.scope !== scopeFilter && p.scope !== 'both') {
        return false;
      }
      if (!q) return true;
      return (
        p.name.toLowerCase().includes(q) ||
        p.purpose.toLowerCase().includes(q) ||
        p.androidMechanism.toLowerCase().includes(q)
      );
    });
  }, [scopeFilter, query]);

  return (
    <div className="space-y-6">
      <section className="bg-white border border-slate-200 rounded-lg p-6 space-y-4">
        <div>
          <h1 className="text-xl font-semibold text-slate-900">
            Wayland Protocol Compatibility &amp; Boundary Matrix
          </h1>
          <p className="mt-1 text-sm text-slate-600">
            Protocols exposed on <code className="font-mono text-xs">wayland-host-0</code> (Parent
            Host Server) serve nested compositor backends; client protocols such as{' '}
            <code className="font-mono text-xs">layer-shell</code> and{' '}
            <code className="font-mono text-xs">screencopy</code> belong strictly to the nested
            compositor&apos;s own <code className="font-mono text-xs">wayland-1</code> socket.
          </p>
        </div>

        {/* Filter Toolbar */}
        <div className="flex flex-col sm:flex-row sm:items-center justify-between gap-3 pt-2 border-t border-slate-200">
          <div className="flex items-center gap-1 p-1 bg-slate-100 rounded-lg self-start">
            {[
              { id: 'all' as const, label: 'All Protocols' },
              { id: 'parent-host' as const, label: 'Parent Host Server' },
              { id: 'nested-client' as const, label: 'Nested Client Boundary' },
            ].map((btn) => (
              <button
                key={btn.id}
                type="button"
                onClick={() => setScopeFilter(btn.id)}
                className={`px-3 py-1.5 text-xs font-medium rounded-md transition-colors whitespace-nowrap shrink-0 ${
                  scopeFilter === btn.id
                    ? 'bg-white text-slate-900 shadow-sm'
                    : 'text-slate-600 hover:text-slate-900'
                }`}
              >
                {btn.label}
              </button>
            ))}
          </div>

          <div className="w-full sm:w-72">
            <label htmlFor="protocol-search" className="sr-only">
              Filter protocols
            </label>
            <input
              id="protocol-search"
              type="search"
              value={query}
              onChange={(e) => setQuery(e.target.value)}
              placeholder="Filter by protocol or mechanism..."
              className="w-full px-3 py-1.5 text-sm bg-white border border-slate-300 rounded-lg text-slate-900 placeholder:text-slate-400 focus:outline-none focus:ring-2 focus:ring-blue-600"
            />
          </div>
        </div>

        {/* Protocol Table */}
        <div className="overflow-x-auto">
          <table className="w-full text-left border-collapse text-sm" data-testid="protocol-table">
            <thead>
              <tr className="border-b border-slate-200 text-xs text-slate-500">
                <th className="py-2.5 pr-4 font-medium">Protocol Global</th>
                <th className="py-2.5 pr-4 font-medium">Ver</th>
                <th className="py-2.5 pr-4 font-medium">Boundary</th>
                <th className="py-2.5 pr-4 font-medium">Priority / State</th>
                <th className="py-2.5 pr-4 font-medium">Purpose</th>
                <th className="py-2.5 font-medium">Android / Bridge Mechanism</th>
              </tr>
            </thead>
            <tbody className="divide-y divide-slate-100">
              {filtered.length === 0 ? (
                <tr>
                  <td colSpan={6} className="py-8 text-center text-sm text-slate-500">
                    No Wayland protocols match &ldquo;{query}&rdquo;.
                  </td>
                </tr>
              ) : (
                filtered.map((proto) => (
                  <tr key={proto.name} className="hover:bg-slate-50/70">
                    <td className="py-3 pr-4 font-mono text-xs font-semibold text-slate-900 whitespace-nowrap">
                      {proto.name}
                    </td>
                    <td className="py-3 pr-4 font-mono text-xs text-slate-600 whitespace-nowrap">
                      {proto.version}
                    </td>
                    <td className="py-3 pr-4 text-xs text-slate-700 whitespace-nowrap">
                      {proto.scope === 'parent-host'
                        ? 'Parent Host'
                        : proto.scope === 'nested-client'
                        ? 'Nested Client'
                        : 'Host + Client'}
                    </td>
                    <td className="py-3 pr-4 text-xs whitespace-nowrap">
                      <span className="font-mono text-slate-600">{proto.priority}</span>
                      <span className="mx-1.5 text-slate-300">·</span>
                      <span
                        className={
                          proto.state === 'Implemented'
                            ? 'text-emerald-700 font-medium'
                            : proto.state === 'Planned'
                            ? 'text-blue-700 font-medium'
                            : 'text-slate-600'
                        }
                      >
                        {proto.state}
                      </span>
                    </td>
                    <td className="py-3 pr-4 text-xs text-slate-600 max-w-xs">{proto.purpose}</td>
                    <td className="py-3 text-xs text-slate-700 max-w-sm">
                      {proto.androidMechanism}
                    </td>
                  </tr>
                ))
              )}
            </tbody>
          </table>
        </div>
      </section>
    </div>
  );
};
