import React, { useMemo, useState } from 'react';
import { Search, Terminal, FileCode2, ArrowUpRight } from 'lucide-react';
import {
  ARCHITECTURE_LAYERS,
  OMNI_APPLETS,
  type AppletCategory,
  type AppletSpec,
} from '../data/omnivaultData';

export interface RepoSummaryData {
  counts: {
    totalFiles: number;
    c89Sources: number;
    cpp20Sources: number;
    headers: number;
    shellScripts: number;
    docsAndSpecs: number;
    totalBytes: number;
  };
  byCategory: Record<string, number>;
}

interface OverviewViewProps {
  summary: RepoSummaryData | null;
  loadingSummary: boolean;
  onRunCommand: (cmd: string) => void;
  onOpenSourceFile: (path: string) => void;
}

const CATEGORIES: Array<'All' | AppletCategory> = [
  'All',
  'System & PID 1 Init',
  'Filesystem & Data',
  'Codecs & Digests',
  'Process, Storage & Kernel',
  'Pattern & Stream',
  'Network Stack',
  'Viewers & TUI',
  'Rescue Shells',
];

function formatKb(bytes: number): string {
  if (bytes >= 1024 * 1024) return `${(bytes / (1024 * 1024)).toFixed(2)} MB`;
  return `${Math.round(bytes / 1024)} KB`;
}

export const OverviewView: React.FC<OverviewViewProps> = ({
  summary,
  loadingSummary,
  onRunCommand,
  onOpenSourceFile,
}) => {
  const [selectedLayerId, setSelectedLayerId] = useState<string>(ARCHITECTURE_LAYERS[0].id);
  const [appletQuery, setAppletQuery] = useState('');
  const [categoryFilter, setCategoryFilter] = useState<'All' | AppletCategory>('All');

  const selectedLayer = useMemo(
    () => ARCHITECTURE_LAYERS.find((l) => l.id === selectedLayerId) ?? ARCHITECTURE_LAYERS[0],
    [selectedLayerId]
  );

  const filteredApplets = useMemo(() => {
    const q = appletQuery.trim().toLowerCase();
    return OMNI_APPLETS.filter((a: AppletSpec) => {
      if (categoryFilter !== 'All' && a.category !== categoryFilter) return false;
      if (!q) return true;
      return (
        a.name.toLowerCase().includes(q) ||
        a.summary.toLowerCase().includes(q) ||
        a.handler.toLowerCase().includes(q) ||
        a.moduleFile.toLowerCase().includes(q)
      );
    });
  }, [appletQuery, categoryFilter]);

  return (
    <div className="space-y-8">
      {/* Repository Metric Strip */}
      <section aria-label="Repository inventory">
        <div className="grid grid-cols-2 lg:grid-cols-4 border border-slate-800 rounded-lg bg-slate-900/60 divide-y lg:divide-y-0 lg:divide-x divide-slate-800">
          <div className="p-5">
            <p className="text-xs text-slate-400">Registered Applets</p>
            <p className="mt-1.5 text-2xl font-semibold text-slate-100 font-mono tabular-nums">
              {OMNI_APPLETS.length}
            </p>
            <p className="mt-1 text-xs text-slate-500">Sorted .rodata binary search</p>
          </div>

          <div className="p-5">
            <p className="text-xs text-slate-400">C89 &amp; C++20 Sources</p>
            <p className="mt-1.5 text-2xl font-semibold text-slate-100 font-mono tabular-nums">
              {loadingSummary || !summary
                ? '—'
                : `${summary.counts.c89Sources} / ${summary.counts.cpp20Sources}`}
            </p>
            <p className="mt-1 text-xs text-slate-500">
              {summary ? `${summary.counts.headers} header interfaces` : 'Inspecting workspace'}
            </p>
          </div>

          <div className="p-5">
            <p className="text-xs text-slate-400">Repository Files</p>
            <p className="mt-1.5 text-2xl font-semibold text-slate-100 font-mono tabular-nums">
              {loadingSummary || !summary ? '—' : summary.counts.totalFiles}
            </p>
            <p className="mt-1 text-xs text-slate-500">
              {summary ? formatKb(summary.counts.totalBytes) : 'Calculating footprint'}
            </p>
          </div>

          <div className="p-5">
            <p className="text-xs text-slate-400">Architecture Layers</p>
            <p className="mt-1.5 text-2xl font-semibold text-slate-100 font-mono tabular-nums">5</p>
            <p className="mt-1 text-xs text-slate-500">arch-utils through Echelon</p>
          </div>
        </div>
      </section>

      {/* 5-Layer Architecture Explorer */}
      <section className="space-y-4">
        <div className="flex flex-col sm:flex-row sm:items-end justify-between gap-2">
          <div>
            <h2 className="text-lg font-semibold text-slate-100">Five-Layer Systems Hierarchy</h2>
            <p className="text-sm text-slate-400">
              Select a layer to inspect its modules, build contract, and jump directly to C89/C++20 source files.
            </p>
          </div>
          <button
            type="button"
            onClick={() => onOpenSourceFile('docs/ABI.md')}
            className="inline-flex items-center gap-1.5 text-xs font-medium text-cyan-400 hover:text-cyan-300 transition-colors whitespace-nowrap shrink-0 cursor-pointer"
          >
            Read C ABI Specification
            <ArrowUpRight className="w-3.5 h-3.5" />
          </button>
        </div>

        <div className="grid grid-cols-1 lg:grid-cols-12 border border-slate-800 rounded-lg bg-slate-900/50 overflow-hidden">
          {/* Layer selector column */}
          <div className="lg:col-span-5 divide-y divide-slate-800 border-b lg:border-b-0 lg:border-r border-slate-800">
            {ARCHITECTURE_LAYERS.map((layer) => {
              const active = layer.id === selectedLayer.id;
              return (
                <button
                  key={layer.id}
                  type="button"
                  onClick={() => setSelectedLayerId(layer.id)}
                  className={`w-full text-left px-5 py-4 transition-colors cursor-pointer ${
                    active
                      ? 'bg-slate-800/80 text-slate-100'
                      : 'hover:bg-slate-800/40 text-slate-300'
                  }`}
                >
                  <div className="flex items-center justify-between gap-3">
                    <span className="text-sm font-semibold">
                      {layer.layerNumber} · {layer.name}
                    </span>
                    <span
                      className={`text-xs font-mono tabular-nums ${
                        active ? 'text-cyan-400' : 'text-slate-500'
                      }`}
                    >
                      {layer.keyModules.length} modules
                    </span>
                  </div>
                  <p className="mt-1 text-xs text-slate-400 line-clamp-1">{layer.subtitle}</p>
                </button>
              );
            })}
          </div>

          {/* Selected layer detail */}
          <div className="lg:col-span-7 p-6 flex flex-col justify-between gap-6">
            <div className="space-y-4">
              <div>
                <p className="text-xs text-cyan-400 font-medium">
                  {selectedLayer.layerNumber} · {selectedLayer.standard}
                </p>
                <h3 className="mt-1 text-xl font-semibold text-slate-100">
                  {selectedLayer.name} — {selectedLayer.subtitle}
                </h3>
                <p className="mt-2.5 text-sm leading-relaxed text-slate-300">
                  {selectedLayer.description}
                </p>
              </div>

              <div className="pt-4 border-t border-slate-800">
                <p className="text-xs text-slate-400 mb-2.5">Key Implementation Modules</p>
                <div className="grid grid-cols-1 sm:grid-cols-2 gap-1.5">
                  {selectedLayer.keyModules.map((mod) => (
                    <button
                      key={mod}
                      type="button"
                      onClick={() => onOpenSourceFile(`omnivault/${mod}`)}
                      className="flex items-center justify-between px-3 py-2 text-left text-xs font-mono text-slate-300 hover:text-cyan-300 hover:bg-slate-800/70 rounded transition-colors cursor-pointer"
                    >
                      <span className="truncate">{mod}</span>
                      <FileCode2 className="w-3.5 h-3.5 text-slate-500 shrink-0 ml-2" />
                    </button>
                  ))}
                </div>
              </div>
            </div>

            <div className="pt-4 border-t border-slate-800 flex flex-wrap items-center justify-between gap-3 text-xs text-slate-400">
              <span>
                Staging / Export:{' '}
                <code className="text-slate-200 font-mono">{selectedLayer.exportTarget}</code>
              </span>
              <button
                type="button"
                onClick={() => onOpenSourceFile('omnivault/Makefile')}
                className="text-cyan-400 hover:text-cyan-300 font-medium cursor-pointer whitespace-nowrap"
              >
                Open Makefile
              </button>
            </div>
          </div>
        </div>
      </section>

      {/* 55-Applet Registry Data Grid */}
      <section className="space-y-4">
        <div className="flex flex-col md:flex-row md:items-center justify-between gap-4">
          <div>
            <h2 className="text-lg font-semibold text-slate-100">
              Multi-Call Applet Registry
            </h2>
            <p className="text-sm text-slate-400">
              Mirrored directly from <code className="text-slate-300">omnivault/omni_core.c</code>. Click any applet to run its example in the console or inspect its C/C++ implementation.
            </p>
          </div>

          <div className="relative w-full md:w-72">
            <Search className="w-4 h-4 text-slate-500 absolute left-3 top-1/2 -translate-y-1/2 pointer-events-none" />
            <input
              type="text"
              value={appletQuery}
              onChange={(e) => setAppletQuery(e.target.value)}
              placeholder="Filter 55 applets or handlers..."
              className="w-full pl-9 pr-3 py-2 text-sm bg-slate-900 border border-slate-800 rounded-md text-slate-100 placeholder:text-slate-500 focus:outline-none focus:border-cyan-500"
            />
          </div>
        </div>

        {/* Functional category segmented filter */}
        <div className="flex items-center gap-1 overflow-x-auto pb-1">
          {CATEGORIES.map((cat) => {
            const active = categoryFilter === cat;
            return (
              <button
                key={cat}
                type="button"
                onClick={() => setCategoryFilter(cat)}
                className={`px-3 py-1.5 text-xs font-medium rounded-md transition-colors whitespace-nowrap shrink-0 cursor-pointer ${
                  active
                    ? 'bg-slate-800 text-cyan-300'
                    : 'text-slate-400 hover:text-slate-200 hover:bg-slate-900'
                }`}
              >
                {cat}
              </button>
            );
          })}
        </div>

        <div className="border border-slate-800 rounded-lg overflow-hidden bg-slate-900/50">
          <div className="overflow-x-auto">
            <table className="w-full text-left border-collapse">
              <thead>
                <tr className="border-b border-slate-800 text-xs text-slate-400 bg-slate-900/90">
                  <th className="py-3 px-4 font-medium">Applet</th>
                  <th className="py-3 px-4 font-medium">Category &amp; Tier</th>
                  <th className="py-3 px-4 font-medium">Handler Symbol</th>
                  <th className="py-3 px-4 font-medium">Summary</th>
                  <th className="py-3 px-4 font-medium text-right">Flags</th>
                  <th className="py-3 px-4 font-medium text-right">Actions</th>
                </tr>
              </thead>
              <tbody className="divide-y divide-slate-800/80 text-sm">
                {filteredApplets.length === 0 ? (
                  <tr>
                    <td colSpan={6} className="py-10 px-4 text-center text-slate-400">
                      No applets matched &ldquo;{appletQuery}&rdquo;.
                    </td>
                  </tr>
                ) : (
                  filteredApplets.map((app) => (
                    <tr
                      key={app.name}
                      className="hover:bg-slate-800/40 transition-colors"
                    >
                      <td className="py-2.5 px-4 font-mono text-sm font-medium text-cyan-300 whitespace-nowrap">
                        {app.name}
                      </td>
                      <td className="py-2.5 px-4 text-xs text-slate-400 whitespace-nowrap">
                        <span>{app.category}</span>
                        <span className="mx-1.5 text-slate-600">·</span>
                        <span className="text-slate-300">{app.tier}</span>
                      </td>
                      <td className="py-2.5 px-4 font-mono text-xs text-slate-300 whitespace-nowrap">
                        {app.handler}
                      </td>
                      <td className="py-2.5 px-4 text-xs text-slate-300 max-w-md">
                        {app.summary}
                      </td>
                      <td className="py-2.5 px-4 font-mono text-xs text-slate-400 text-right tabular-nums whitespace-nowrap">
                        {app.flags.length}
                      </td>
                      <td className="py-2.5 px-4 text-right whitespace-nowrap">
                        <div className="inline-flex items-center gap-3">
                          <button
                            type="button"
                            onClick={() => onRunCommand(app.example)}
                            className="inline-flex items-center gap-1 text-xs font-medium text-cyan-400 hover:text-cyan-300 cursor-pointer"
                            title={`Run: ${app.example}`}
                          >
                            <Terminal className="w-3.5 h-3.5" />
                            Run
                          </button>
                          <button
                            type="button"
                            onClick={() => onOpenSourceFile(app.moduleFile)}
                            className="inline-flex items-center gap-1 text-xs font-medium text-slate-400 hover:text-slate-200 cursor-pointer"
                            title={`Open ${app.moduleFile}`}
                          >
                            <FileCode2 className="w-3.5 h-3.5" />
                            Source
                          </button>
                        </div>
                      </td>
                    </tr>
                  ))
                )}
              </tbody>
            </table>
          </div>
          <div className="px-4 py-2.5 border-t border-slate-800 bg-slate-900/70 text-xs text-slate-400 flex items-center justify-between">
            <span className="tabular-nums">
              Showing {filteredApplets.length} of {OMNI_APPLETS.length} compiled applets
            </span>
            <span>Chain operators: <code className="text-slate-300">::</code> (sequential) · <code className="text-slate-300">++</code> (conditional AND)</span>
          </div>
        </div>
      </section>
    </div>
  );
};
