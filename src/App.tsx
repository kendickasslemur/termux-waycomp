import { useState } from 'react';
import { SidebarNav, WorkbenchTab } from './components/SidebarNav';
import { OverviewView } from './components/OverviewView';
import { GraphicsSimulatorView } from './components/GraphicsSimulatorView';
import { ProtocolMatrixView } from './components/ProtocolMatrixView';
import { CompositorsRoadmapView } from './components/CompositorsRoadmapView';
import { SourceDoctorView } from './components/SourceDoctorView';

const TAB_LABELS: Record<WorkbenchTab, string> = {
  overview: 'Architecture & Feasibility',
  graphics: 'Graphics & Sync Simulator',
  protocols: 'Wayland Protocol Matrix',
  compositors: 'Compositors & Roadmap',
  source: 'Native Source & Doctor Probe',
};

export default function App() {
  const [activeTab, setActiveTab] = useState<WorkbenchTab>('overview');
  const [selectedSourceFile, setSelectedSourceFile] = useState<string | null>(null);

  const handleOpenSourceFile = (filePath: string) => {
    setSelectedSourceFile(filePath);
    setActiveTab('source');
  };

  return (
    <div className="min-h-screen flex flex-col md:flex-row bg-slate-50 text-slate-900">
      <SidebarNav activeTab={activeTab} onSelectTab={setActiveTab} />

      <div className="flex-1 min-w-0 flex flex-col">
        {/* Top Breadcrumb Header */}
        <header className="bg-white border-b border-slate-200 px-4 sm:px-6 py-3.5 flex items-center justify-between gap-4">
          <div className="text-xs sm:text-sm text-slate-500 truncate min-w-0">
            <span className="hidden sm:inline">termux-waycomp</span>
            <span className="hidden sm:inline mx-2 text-slate-300">/</span>
            <span className="font-semibold text-slate-900">{TAB_LABELS[activeTab]}</span>
          </div>

          <button
            type="button"
            onClick={() => handleOpenSourceFile('docs/ARCHITECTURE.md')}
            className="px-3.5 py-1.5 text-xs font-medium bg-blue-700 text-white rounded-lg hover:bg-blue-800 transition-colors whitespace-nowrap shrink-0"
          >
            Architecture Spec
          </button>
        </header>

        <main className="flex-1 p-5 md:p-8 max-w-6xl w-full mx-auto">
          {activeTab === 'overview' && (
            <OverviewView
              onOpenSourceFile={handleOpenSourceFile}
              onNavigateTab={setActiveTab}
            />
          )}
          {activeTab === 'graphics' && <GraphicsSimulatorView />}
          {activeTab === 'protocols' && <ProtocolMatrixView />}
          {activeTab === 'compositors' && <CompositorsRoadmapView />}
          {activeTab === 'source' && (
            <SourceDoctorView initialFilePath={selectedSourceFile} />
          )}
        </main>
      </div>
    </div>
  );
}
