import React from 'react';
import {
  Layers,
  Cpu,
  Network,
  Grid,
  FileCode2,
} from 'lucide-react';

export type WorkbenchTab =
  | 'overview'
  | 'graphics'
  | 'protocols'
  | 'compositors'
  | 'source';

interface SidebarNavProps {
  activeTab: WorkbenchTab;
  onSelectTab: (tab: WorkbenchTab) => void;
}

const NAV_ITEMS: { id: WorkbenchTab; label: string; subtitle: string; icon: React.ComponentType<{ className?: string }> }[] = [
  { id: 'overview', label: 'Architecture', subtitle: 'Feasibility & Topology', icon: Layers },
  { id: 'graphics', label: 'Graphics & Sync', subtitle: 'AHB / DMA-BUF Simulator', icon: Cpu },
  { id: 'protocols', label: 'Protocol Matrix', subtitle: 'Host vs Nested Boundary', icon: Network },
  { id: 'compositors', label: 'Compositors', subtitle: 'wlroots & Aquamarine', icon: Grid },
  { id: 'source', label: 'Source & Doctor', subtitle: 'C11 / NDK / Probe', icon: FileCode2 },
];

export const SidebarNav: React.FC<SidebarNavProps> = ({ activeTab, onSelectTab }) => {
  return (
    <aside className="w-full md:w-64 shrink-0 border-b md:border-b-0 md:border-r border-slate-200 bg-white">
      <div className="px-5 py-4 border-b border-slate-200">
        <div className="text-base font-bold tracking-tight text-slate-900 whitespace-nowrap">
          termux-waycomp
        </div>
        <div className="mt-0.5 text-xs text-slate-500">
          Android Wayland Infrastructure · SM8150 Reference
        </div>
      </div>

      <nav aria-label="Primary sections" className="p-2 flex md:flex-col gap-1 overflow-x-auto">
        {NAV_ITEMS.map((item) => {
          const Icon = item.icon;
          const active = activeTab === item.id;
          return (
            <button
              key={item.id}
              type="button"
              onClick={() => onSelectTab(item.id)}
              aria-current={active ? 'page' : undefined}
              className={`flex items-center gap-3 px-3 py-2.5 rounded-lg text-left transition-colors whitespace-nowrap shrink-0 md:whitespace-normal ${
                active
                  ? 'bg-blue-50 text-blue-800 font-semibold'
                  : 'text-slate-600 hover:bg-slate-100 hover:text-slate-900 font-medium'
              }`}
            >
              <Icon className={`w-4 h-4 shrink-0 ${active ? 'text-blue-700' : 'text-slate-400'}`} />
              <div className="min-w-0">
                <div className="text-sm leading-tight whitespace-nowrap">{item.label}</div>
                <div className="hidden md:block text-xs text-slate-500 font-normal mt-0.5 truncate">
                  {item.subtitle}
                </div>
              </div>
            </button>
          );
        })}
      </nav>
    </aside>
  );
};
