import React, { useState } from 'react';
import { RotateCw, Square, Play, AlertTriangle, ShieldCheck, Package } from 'lucide-react';
import type { EchelonService, ServiceState, SimulatedPackage } from '../data/omnivaultData';

interface EchelonEvent {
  id: number;
  time: string;
  unit: string;
  message: string;
}

interface EchelonViewProps {
  services: EchelonService[];
  events: EchelonEvent[];
  onControl: (action: 'start' | 'stop' | 'restart' | 'fault' | 'recover-all', serviceId?: string) => void;
  packages: SimulatedPackage[];
  onTogglePackage: (pkgName: string, install: boolean) => string;
}

function stateTextClass(state: ServiceState): string {
  switch (state) {
    case 'ACTIVE':
      return 'text-emerald-400';
    case 'RECOVERING':
    case 'STARTING':
    case 'DEGRADED':
      return 'text-amber-400';
    case 'FAILED':
      return 'text-rose-400';
    case 'STOPPED':
    default:
      return 'text-slate-500';
  }
}

export const EchelonView: React.FC<EchelonViewProps> = ({
  services,
  events,
  onControl,
  packages,
  onTogglePackage,
}) => {
  const [distroFilter, setDistroFilter] = useState<'all' | 'debian' | 'fedora' | 'arch'>('all');
  const [pkgNotice, setPkgNotice] = useState<string | null>(null);

  const activeCount = services.filter((s) => s.state === 'ACTIVE').length;
  const degradedCount = services.filter(
    (s) => s.state === 'FAILED' || s.state === 'DEGRADED' || s.state === 'RECOVERING'
  ).length;
  const totalBootMs = services.reduce((sum, s) => sum + s.bootMs, 0);

  const filteredPackages = packages.filter((p) =>
    distroFilter === 'all' ? true : p.distro === distroFilter
  );

  return (
    <div className="space-y-8">
      {/* Header + Recovery CTA */}
      <div className="flex flex-col md:flex-row md:items-end justify-between gap-4">
        <div>
          <h2 className="text-lg font-semibold text-slate-100">
            Echelon /INIT Supervisor &amp; Package Trifecta
          </h2>
          <p className="text-sm text-slate-400">
            Models Solarus (zero-heap C89 PID 1) + Titan (C++20 DAG supervisor with A/B shared memory slots) and Layer 2 tri-distro package transactions.
          </p>
        </div>

        <button
          type="button"
          onClick={() => onControl('recover-all')}
          className="inline-flex items-center gap-1.5 px-3.5 py-2 text-xs font-medium text-slate-950 bg-cyan-400 hover:bg-cyan-300 rounded-md transition-colors whitespace-nowrap shrink-0 cursor-pointer"
        >
          <ShieldCheck className="w-3.5 h-3.5" />
          Run Solarus Recovery Ladder
        </button>
      </div>

      {/* Summary strip */}
      <div className="grid grid-cols-2 lg:grid-cols-4 border border-slate-800 rounded-lg bg-slate-900/50 divide-y lg:divide-y-0 lg:divide-x divide-slate-800">
        <div className="p-4">
          <p className="text-xs text-slate-400">Active Units</p>
          <p className="mt-1 text-xl font-mono font-semibold text-slate-100 tabular-nums">
            {activeCount} / {services.length}
          </p>
        </div>
        <div className="p-4">
          <p className="text-xs text-slate-400">Faulted / Degraded</p>
          <p className={`mt-1 text-xl font-mono font-semibold tabular-nums ${degradedCount > 0 ? 'text-amber-400' : 'text-emerald-400'}`}>
            {degradedCount}
          </p>
        </div>
        <div className="p-4">
          <p className="text-xs text-slate-400">Cumulative Boot Blame</p>
          <p className="mt-1 text-xl font-mono font-semibold text-slate-100 tabular-nums">
            {totalBootMs} ms
          </p>
        </div>
        <div className="p-4">
          <p className="text-xs text-slate-400">Installed Packages</p>
          <p className="mt-1 text-xl font-mono font-semibold text-slate-100 tabular-nums">
            {packages.filter((p) => p.installed).length} / {packages.length}
          </p>
        </div>
      </div>

      {/* Titan DAG Services Table */}
      <section className="space-y-3">
        <h3 className="text-sm font-semibold text-slate-200">
          Titan Dependency DAG &amp; Fault Injection (PF-01 .. PF-08)
        </h3>

        <div className="border border-slate-800 rounded-lg bg-slate-900/50 overflow-hidden">
          <div className="overflow-x-auto">
            <table className="w-full text-left border-collapse">
              <thead>
                <tr className="border-b border-slate-800 text-xs text-slate-400 bg-slate-900/90">
                  <th className="py-3 px-4 font-medium">Unit &amp; Tier</th>
                  <th className="py-3 px-4 font-medium">State</th>
                  <th className="py-3 px-4 font-medium">PID / SHM</th>
                  <th className="py-3 px-4 font-medium">Dependencies</th>
                  <th className="py-3 px-4 font-medium text-right">Boot</th>
                  <th className="py-3 px-4 font-medium text-right">Controls</th>
                </tr>
              </thead>
              <tbody className="divide-y divide-slate-800/80 text-xs">
                {services.map((svc) => (
                  <tr key={svc.id} className="hover:bg-slate-800/40 transition-colors">
                    <td className="py-3 px-4">
                      <p className="font-mono font-medium text-slate-100">{svc.name}</p>
                      <p className="text-slate-500 mt-0.5">{svc.tier} · {svc.description}</p>
                    </td>
                    <td className={`py-3 px-4 font-mono font-medium whitespace-nowrap ${stateTextClass(svc.state)}`}>
                      {svc.state}
                      {svc.restarts > 0 && (
                        <span className="ml-1.5 text-slate-500 tabular-nums">({svc.restarts}x)</span>
                      )}
                    </td>
                    <td className="py-3 px-4 font-mono text-slate-300 tabular-nums whitespace-nowrap">
                      {svc.pid ?? '—'} · Slot {svc.shmSlot}
                    </td>
                    <td className="py-3 px-4 font-mono text-slate-400">
                      {svc.deps.length > 0 ? svc.deps.join(', ') : 'Root (PID 1)'}
                    </td>
                    <td className="py-3 px-4 font-mono text-slate-300 text-right tabular-nums whitespace-nowrap">
                      {svc.bootMs} ms
                    </td>
                    <td className="py-3 px-4 text-right whitespace-nowrap">
                      <div className="inline-flex items-center gap-2">
                        {svc.state === 'STOPPED' || svc.state === 'FAILED' ? (
                          <button
                            type="button"
                            onClick={() => onControl('start', svc.id)}
                            className="inline-flex items-center gap-1 px-2 py-1 text-emerald-400 hover:bg-slate-800 rounded cursor-pointer"
                            title="Start unit"
                          >
                            <Play className="w-3.5 h-3.5" />
                            Start
                          </button>
                        ) : (
                          <button
                            type="button"
                            disabled={svc.id === 'solaris-pid1'}
                            onClick={() => onControl('stop', svc.id)}
                            className="inline-flex items-center gap-1 px-2 py-1 text-slate-300 hover:bg-slate-800 disabled:opacity-30 rounded cursor-pointer"
                            title={svc.id === 'solaris-pid1' ? 'PID 1 cannot be stopped' : 'Stop unit'}
                          >
                            <Square className="w-3 h-3" />
                            Stop
                          </button>
                        )}
                        <button
                          type="button"
                          onClick={() => onControl('restart', svc.id)}
                          className="inline-flex items-center gap-1 px-2 py-1 text-cyan-400 hover:bg-slate-800 rounded cursor-pointer"
                          title="Restart unit and flip A/B SHM generation"
                        >
                          <RotateCw className="w-3.5 h-3.5" />
                          Restart
                        </button>
                        <button
                          type="button"
                          disabled={svc.id === 'solaris-pid1'}
                          onClick={() => onControl('fault', svc.id)}
                          className="inline-flex items-center gap-1 px-2 py-1 text-amber-400 hover:bg-slate-800 disabled:opacity-30 rounded cursor-pointer"
                          title="Inject fault to test DAG cascading and recovery"
                        >
                          <AlertTriangle className="w-3.5 h-3.5" />
                          Fault
                        </button>
                      </div>
                    </td>
                  </tr>
                ))}
              </tbody>
            </table>
          </div>
        </div>
      </section>

      {/* Bottom 2-column split: Event Log + Tri-Distro Package VTable */}
      <div className="grid grid-cols-1 lg:grid-cols-12 gap-6">
        <section className="lg:col-span-5 border border-slate-800 rounded-lg bg-slate-900/50 flex flex-col">
          <div className="px-4 py-3 border-b border-slate-800 flex items-center justify-between">
            <h3 className="text-sm font-semibold text-slate-200">OMNI-SPEECH Event Journal</h3>
            <span className="text-xs font-mono text-slate-500 tabular-nums">{events.length} events</span>
          </div>
          <div className="p-4 font-mono text-xs space-y-2.5 max-h-72 overflow-y-auto">
            {events.map((ev) => (
              <div key={ev.id} className="leading-relaxed">
                <span className="text-slate-500 tabular-nums">{ev.time}</span>
                <span className="mx-2 text-cyan-400">{ev.unit}</span>
                <span className="text-slate-300">{ev.message}</span>
              </div>
            ))}
          </div>
        </section>

        <section className="lg:col-span-7 border border-slate-800 rounded-lg bg-slate-900/50 flex flex-col">
          <div className="px-4 py-3 border-b border-slate-800 flex flex-wrap items-center justify-between gap-2">
            <div className="flex items-center gap-2">
              <Package className="w-4 h-4 text-slate-400" />
              <h3 className="text-sm font-semibold text-slate-200">Layer 2 Package Trifecta</h3>
            </div>
            <div className="inline-flex items-center gap-1">
              {(['all', 'debian', 'fedora', 'arch'] as const).map((d) => (
                <button
                  key={d}
                  type="button"
                  onClick={() => setDistroFilter(d)}
                  className={`px-2.5 py-1 text-xs font-medium rounded cursor-pointer transition-colors ${
                    distroFilter === d
                      ? 'bg-slate-800 text-cyan-300'
                      : 'text-slate-400 hover:text-slate-200'
                  }`}
                >
                  {d === 'all' ? 'All' : d === 'debian' ? 'runepkg (.deb)' : d === 'fedora' ? 'util_dvf (.rpm)' : 'pacfiend (.zst)'}
                </button>
              ))}
            </div>
          </div>

          {pkgNotice && (
            <div className="px-4 py-2 border-b border-slate-800 bg-slate-950/70 text-xs font-mono text-cyan-300">
              {pkgNotice}
            </div>
          )}

          <div className="divide-y divide-slate-800/80 max-h-72 overflow-y-auto">
            {filteredPackages.map((pkg) => (
              <div
                key={pkg.name}
                className="px-4 py-3 flex items-center justify-between gap-4 hover:bg-slate-800/30"
              >
                <div className="min-w-0">
                  <div className="flex items-center gap-2 text-xs">
                    <span className="font-mono font-medium text-slate-100 truncate">{pkg.name}</span>
                    <span className="text-slate-500 font-mono">{pkg.version}</span>
                    <span className="text-slate-600">·</span>
                    <span className="text-slate-400 font-mono">{pkg.format}</span>
                  </div>
                  <p className="text-xs text-slate-500 mt-0.5 truncate">{pkg.summary}</p>
                </div>
                <div className="flex items-center gap-3 shrink-0">
                  <span className="text-xs font-mono text-slate-500 tabular-nums">{pkg.sizeKb} KB</span>
                  <button
                    type="button"
                    onClick={() => setPkgNotice(onTogglePackage(pkg.name, !pkg.installed))}
                    className={`px-2.5 py-1 text-xs font-medium rounded border transition-colors cursor-pointer whitespace-nowrap ${
                      pkg.installed
                        ? 'border-slate-700 text-slate-300 hover:text-rose-300 hover:border-rose-500/40'
                        : 'border-cyan-500/40 text-cyan-300 hover:bg-cyan-500/10'
                    }`}
                  >
                    {pkg.installed ? 'Remove' : 'Install'}
                  </button>
                </div>
              </div>
            ))}
          </div>
        </section>
      </div>
    </div>
  );
};
