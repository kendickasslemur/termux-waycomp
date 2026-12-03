import React, { useEffect, useState } from 'react';
import { FileText, Folder, Terminal, RefreshCw, Info, Smartphone, Copy, Check } from 'lucide-react';

interface RepoNode {
  name: string;
  path: string;
  kind: 'file' | 'dir';
  sizeBytes?: number;
  children?: RepoNode[];
}

interface HostProbeResult {
  platform: string;
  arch: string;
  kernelRelease?: string;
  kgslAccessible: boolean;
  renderNodeAccessible: boolean;
  ashmemAccessible: boolean;
  doctorExitCode: number | null;
  doctorOutput: string;
}

interface SourceDoctorViewProps {
  initialFilePath?: string | null;
}

const TERMUX_DOCTOR_CMD = 'termux-waycomp doctor';

export const SourceDoctorView: React.FC<SourceDoctorViewProps> = ({ initialFilePath }) => {
  const [tree, setTree] = useState<RepoNode[]>([]);
  const [treeError, setTreeError] = useState<string | null>(null);
  const [selectedPath, setSelectedPath] = useState<string>(
    initialFilePath || 'docs/ARCHITECTURE.md'
  );
  const [fileContent, setFileContent] = useState<string>('');
  const [loadingFile, setLoadingFile] = useState<boolean>(false);
  const [fileError, setFileError] = useState<string | null>(null);

  const [probe, setProbe] = useState<HostProbeResult | null>(null);
  const [probing, setProbing] = useState<boolean>(false);
  const [copiedCmd, setCopiedCmd] = useState<boolean>(false);

  useEffect(() => {
    if (initialFilePath) {
      setSelectedPath(initialFilePath);
    }
  }, [initialFilePath]);

  useEffect(() => {
    fetch('/api/repo/tree')
      .then((res) => {
        if (!res.ok) throw new Error(`HTTP ${res.status}`);
        return res.json();
      })
      .then((data) => {
        setTree(Array.isArray(data.tree) ? data.tree : []);
        setTreeError(null);
      })
      .catch((err) => setTreeError(String(err)));
  }, []);

  useEffect(() => {
    if (!selectedPath) return;
    setLoadingFile(true);
    setFileError(null);
    fetch(`/api/repo/file?path=${encodeURIComponent(selectedPath)}`)
      .then((res) => {
        if (!res.ok) throw new Error(`HTTP ${res.status}`);
        return res.json();
      })
      .then((data) => {
        setFileContent(typeof data.content === 'string' ? data.content : '');
      })
      .catch((err) => {
        setFileError(String(err));
        setFileContent('');
      })
      .finally(() => setLoadingFile(false));
  }, [selectedPath]);

  const runProbe = () => {
    setProbing(true);
    fetch('/api/host-probe')
      .then((res) => res.json())
      .then((data) => setProbe(data))
      .catch(() => {})
      .finally(() => setProbing(false));
  };

  useEffect(() => {
    runProbe();
  }, []);

  const handleCopyTermuxCmd = () => {
    if (navigator.clipboard && navigator.clipboard.writeText) {
      navigator.clipboard.writeText(TERMUX_DOCTOR_CMD).catch(() => {});
    }
    setCopiedCmd(true);
    window.setTimeout(() => setCopiedCmd(false), 1800);
  };

  const renderNodes = (nodes: RepoNode[], depth = 0): React.ReactNode => {
    return nodes.map((node) => {
      if (node.kind === 'dir') {
        return (
          <div key={node.path}>
            <div
              className="flex items-center gap-1.5 py-1 text-xs font-semibold text-slate-700"
              style={{ paddingLeft: `${depth * 12}px` }}
            >
              <Folder className="w-3.5 h-3.5 text-slate-400 shrink-0" />
              <span className="truncate">{node.name}</span>
            </div>
            {node.children && renderNodes(node.children, depth + 1)}
          </div>
        );
      }

      const active = selectedPath === node.path;
      return (
        <button
          key={node.path}
          type="button"
          onClick={() => setSelectedPath(node.path)}
          className={`w-full flex items-center justify-between gap-2 py-1 pr-2 rounded text-left text-xs transition-colors ${
            active
              ? 'bg-blue-50 text-blue-800 font-semibold'
              : 'text-slate-600 hover:bg-slate-100 hover:text-slate-900'
          }`}
          style={{ paddingLeft: `${depth * 12 + 4}px` }}
        >
          <span className="flex items-center gap-1.5 min-w-0">
            <FileText className="w-3.5 h-3.5 shrink-0 text-slate-400" />
            <span className="truncate font-mono">{node.name}</span>
          </span>
        </button>
      );
    });
  };

  const isNonAndroidHost = probe && !probe.kgslAccessible && !probe.renderNodeAccessible;

  return (
    <div className="space-y-6">
      {/* Live Host Probe & Doctor Section */}
      <section className="bg-white border border-slate-200 rounded-lg p-6 space-y-4">
        <div className="flex flex-wrap items-center justify-between gap-3">
          <div>
            <h1 className="text-xl font-semibold text-slate-900">
              Native Source Inspector &amp; Host Environment Probe
            </h1>
            <p className="mt-1 text-sm text-slate-600">
              Executes the compiled C11 <code className="font-mono text-xs">termux-waycomp doctor</code> binary on the <strong>web workbench server host</strong>, alongside the native repository source tree.
            </p>
          </div>
          <button
            type="button"
            onClick={runProbe}
            disabled={probing}
            className="inline-flex items-center gap-2 px-3.5 py-2 text-xs font-medium bg-slate-900 text-white rounded-lg hover:bg-slate-800 disabled:opacity-60 transition-colors whitespace-nowrap shrink-0"
          >
            <RefreshCw className={`w-3.5 h-3.5 ${probing ? 'animate-spin' : ''}`} />
            <span>Re-run Doctor Probe</span>
          </button>
        </div>

        {isNonAndroidHost && (
          <div className="flex items-start gap-3 p-3.5 rounded-lg border border-blue-200 bg-blue-50 text-xs text-blue-950">
            <Info className="w-4 h-4 text-blue-700 shrink-0 mt-0.5" />
            <div className="space-y-1">
              <div className="font-semibold">
                Why /dev/kgsl-3d0 shows unavailable in this browser probe
              </div>
              <p className="text-blue-900 leading-relaxed">
                This panel probes the <strong>cloud/server container running the web workbench</strong> ({probe.platform} / {probe.arch}
                {probe.kernelRelease ? ` · kernel ${probe.kernelRelease}` : ''}), which does not expose Qualcomm Adreno kernel nodes.
                On your Android device inside Termux (aarch64), <code className="font-mono">/dev/kgsl-3d0</code> is writable and{' '}
                <code className="font-mono">termux-waycomp doctor</code> exits <code className="font-mono">0</code> with{' '}
                <code className="font-mono">turnip-kgsl</code>.
              </p>
            </div>
          </div>
        )}

        <div className="grid grid-cols-1 xl:grid-cols-12 gap-4 items-stretch">
          <div className="xl:col-span-7 bg-slate-950 text-slate-100 rounded-lg p-4 font-mono text-xs min-w-0">
            <div className="flex items-center justify-between gap-2 text-slate-400 mb-2 pb-2 border-b border-slate-800">
              <span className="flex items-center gap-2 min-w-0">
                <Terminal className="w-3.5 h-3.5 shrink-0" />
                <span className="truncate">
                  Workbench Container Probe · {probe?.platform ?? '...'} / {probe?.arch ?? '...'} · exit=
                  {probe?.doctorExitCode ?? 'n/a'}
                </span>
              </span>
            </div>
            <pre className="whitespace-pre-wrap break-words leading-relaxed" data-testid="doctor-output">
              {probe?.doctorOutput || 'Running probe...'}
            </pre>
          </div>

          <div className="xl:col-span-5 border border-slate-200 bg-slate-50 rounded-lg p-4 flex flex-col justify-between gap-3 min-w-0">
            <div className="space-y-2.5">
              <div className="flex items-center justify-between gap-2">
                <div className="flex items-center gap-2 text-xs font-semibold text-slate-900">
                  <Smartphone className="w-4 h-4 text-slate-700 shrink-0" />
                  <span>Run Directly on Your Phone (Termux ARM64)</span>
                </div>
                <button
                  type="button"
                  onClick={handleCopyTermuxCmd}
                  aria-label="Copy Termux doctor command"
                  className="inline-flex items-center gap-1 px-2 py-1 text-xs font-medium text-slate-700 bg-white border border-slate-300 rounded hover:bg-slate-100 transition-colors shrink-0"
                >
                  {copiedCmd ? <Check className="w-3 h-3 text-emerald-700" /> : <Copy className="w-3 h-3" />}
                  <span>{copiedCmd ? 'Copied' : 'Copy'}</span>
                </button>
              </div>
              <p className="text-xs text-slate-600 leading-relaxed">
                Install the <code className="font-mono">termux-waycomp-android-arm64</code> CI artifact in Termux and run{' '}
                <code className="font-mono font-semibold text-slate-800">{TERMUX_DOCTOR_CMD}</code> to verify your Adreno GPU &amp; Turnip stack directly on-device.
              </p>
              <div className="bg-slate-900 text-emerald-300 rounded p-3 font-mono text-[11px] leading-relaxed overflow-x-auto">
                <div># Expected on Redmi K20 Pro (Termux) · exit=0</div>
                <div className="text-slate-300 mt-1 whitespace-pre">{`  /dev/kgsl-3d0 (Adreno GPU) : accessible (rw)
  Vulkan loader (libvulkan)  : found
  Mesa Turnip ICD (freedreno): found
  AHardwareBuffer NDK ABI    : supported
  Active GPU candidate       : turnip-kgsl`}</div>
              </div>
            </div>

            <div className="border-t border-slate-200 pt-2.5 space-y-1.5">
              <div className="text-[11px] font-semibold uppercase tracking-wide text-slate-500">
                On-Device Quick Launch Sequence
              </div>
              <div className="bg-white border border-slate-200 rounded p-2.5 font-mono text-[11px] text-slate-700 space-y-1">
                <div>1. termux-waycomp doctor</div>
                <div>2. termux-waycomp start</div>
                <div>3. termux-waycomp launch archlinux labwc</div>
              </div>
            </div>
          </div>
        </div>
      </section>

      {/* Repository File Tree & Code Viewer */}
      <section className="bg-white border border-slate-200 rounded-lg overflow-hidden">
        <div className="grid grid-cols-1 lg:grid-cols-12 min-h-[520px]">
          <div className="lg:col-span-4 border-b lg:border-b-0 lg:border-r border-slate-200 p-4 max-h-[560px] overflow-y-auto">
            <div className="text-xs font-semibold text-slate-700 mb-3">
              Repository Files (docs · termux-waycomp · android)
            </div>
            {treeError ? (
              <div className="text-xs text-red-700">Failed to load tree: {treeError}</div>
            ) : tree.length === 0 ? (
              <div className="text-xs text-slate-500">Loading repository tree...</div>
            ) : (
              <div className="space-y-0.5">{renderNodes(tree)}</div>
            )}
          </div>

          <div className="lg:col-span-8 flex flex-col min-w-0">
            <div className="px-4 py-3 border-b border-slate-200 bg-slate-50 flex items-center justify-between gap-4">
              <span className="font-mono text-xs font-semibold text-slate-800 truncate" data-testid="selected-file-path">
                {selectedPath}
              </span>
              <span className="text-xs text-slate-500 whitespace-nowrap shrink-0">
                {loadingFile ? 'Loading...' : `${fileContent.split('\n').length} lines`}
              </span>
            </div>

            <div className="p-4 overflow-auto max-h-[520px] flex-1 bg-white">
              {fileError ? (
                <div className="text-sm text-red-700">Error loading file: {fileError}</div>
              ) : (
                <pre className="font-mono text-xs leading-relaxed text-slate-800 whitespace-pre">
                  {fileContent}
                </pre>
              )}
            </div>
          </div>
        </div>
      </section>
    </div>
  );
};
