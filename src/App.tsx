import React, { useEffect, useState } from 'react';
import {
  Layers,
  Terminal,
  Cpu,
  Activity,
  FolderCode,
  Menu,
  X,
} from 'lucide-react';
import {
  INITIAL_ECHELON_SERVICES,
  INITIAL_PACKAGES,
  type EchelonService,
  type SimulatedPackage,
} from './data/omnivaultData';
import { OverviewView, type RepoSummaryData } from './components/OverviewView';
import { ConsoleView } from './components/ConsoleView';
import { Layer0LabsView } from './components/Layer0LabsView';
import { EchelonView } from './components/EchelonView';
import { SourceBrowserView } from './components/SourceBrowserView';

type SectionId = 'overview' | 'console' | 'labs' | 'echelon' | 'source';

interface NavItem {
  id: SectionId;
  label: string;
  breadcrumb: string;
  icon: React.ComponentType<{ className?: string }>;
}

const NAV_ITEMS: NavItem[] = [
  { id: 'overview', label: 'Architecture & Applets', breadcrumb: 'Overview', icon: Layers },
  { id: 'console', label: 'Multi-Call Console', breadcrumb: 'Console', icon: Terminal },
  { id: 'labs', label: 'Layer 0 Labs', breadcrumb: 'arch-utils Labs', icon: Cpu },
  { id: 'echelon', label: 'Echelon & Packages', breadcrumb: 'Echelon /INIT', icon: Activity },
  { id: 'source', label: 'Source Explorer', breadcrumb: 'Source & ABI', icon: FolderCode },
];

interface EchelonEvent {
  id: number;
  time: string;
  unit: string;
  message: string;
}

function nowStamp(): string {
  return new Date().toTimeString().slice(0, 8);
}

export function App() {
  const [activeSection, setActiveSection] = useState<SectionId>('overview');
  const [mobileNavOpen, setMobileNavOpen] = useState(false);

  const [summary, setSummary] = useState<RepoSummaryData | null>(null);
  const [loadingSummary, setLoadingSummary] = useState(true);

  const [pendingCommand, setPendingCommand] = useState<string | null>(null);
  const [selectedSourcePath, setSelectedSourcePath] = useState<string>('README.md');

  // Shared Echelon supervisor & Tri-Distro package state (synced across Console & Echelon views)
  const [services, setServices] = useState<EchelonService[]>(INITIAL_ECHELON_SERVICES);
  const [events, setEvents] = useState<EchelonEvent[]>([
    { id: 1, time: '00:00:00', unit: 'solaris-pid1', message: 'Zero-heap PID 1 floor initialized (A/B SHM Slot A active)' },
    { id: 2, time: '00:00:00', unit: 'early-mounts', message: 'Mounted /proc, /sys, /dev, /run via omni_orbit' },
    { id: 3, time: '00:00:00', unit: 'echelond-titan', message: 'Upper Echelon C++20 DAG converged (8/8 units nominal)' },
  ]);
  const [packages, setPackages] = useState<SimulatedPackage[]>(INITIAL_PACKAGES);

  useEffect(() => {
    fetch('/api/repo/summary')
      .then((r) => r.json())
      .then((data: RepoSummaryData) => setSummary(data))
      .catch(() => setSummary(null))
      .finally(() => setLoadingSummary(false));
  }, []);

  function appendEvent(unit: string, message: string) {
    setEvents((prev) => [
      { id: Date.now() + Math.random(), time: nowStamp(), unit, message },
      ...prev.slice(0, 49),
    ]);
  }

  function handleEchelonControl(
    action: 'start' | 'stop' | 'restart' | 'fault' | 'recover-all',
    serviceId?: string
  ) {
    if (action === 'recover-all') {
      setServices((prev) =>
        prev.map((s) => ({
          ...s,
          state: 'ACTIVE',
          pid: s.pid ?? Math.floor(200 + Math.random() * 700),
          shmSlot: s.shmSlot === 'A' ? 'B' : 'A',
        }))
      );
      appendEvent('solaris-pid1', 'Recovery ladder executed: all DAG units restored and SHM generation flipped');
      return;
    }

    if (!serviceId) return;

    setServices((prev) => {
      const target = prev.find((s) => s.id === serviceId || s.name === serviceId);
      if (!target) return prev;

      if (action === 'start') {
        appendEvent(target.name, 'Unit started via OMNI-SPEECH control socket');
        return prev.map((s) =>
          s.id === target.id
            ? { ...s, state: 'ACTIVE', pid: s.pid ?? Math.floor(200 + Math.random() * 700) }
            : s
        );
      }

      if (action === 'stop') {
        appendEvent(target.name, 'SIGTERM delivered; unit transitioned to STOPPED');
        return prev.map((s) => {
          if (s.id === target.id) return { ...s, state: 'STOPPED', pid: null };
          if (s.deps.includes(target.id) && s.state === 'ACTIVE') {
            return { ...s, state: 'DEGRADED' };
          }
          return s;
        });
      }

      if (action === 'restart') {
        const nextSlot = target.shmSlot === 'A' ? 'B' : 'A';
        appendEvent(target.name, `Unit restarted cleanly (SHM Slot ${nextSlot}, restarts=${target.restarts + 1})`);
        return prev.map((s) =>
          s.id === target.id
            ? {
                ...s,
                state: 'ACTIVE',
                pid: s.id === 'solaris-pid1' ? 1 : Math.floor(200 + Math.random() * 700),
                restarts: s.restarts + 1,
                shmSlot: nextSlot,
              }
            : s
        );
      }

      // Fault injection
      appendEvent(target.name, 'Fault injected (SIGSEGV); Solarus watchdog notified and dependents marked DEGRADED');
      return prev.map((s) => {
        if (s.id === target.id) return { ...s, state: 'FAILED', pid: null };
        if (s.deps.includes(target.id)) return { ...s, state: 'DEGRADED' };
        return s;
      });
    });
  }

  function handleConsoleServiceAction(
    action: 'start' | 'stop' | 'restart',
    serviceName: string
  ): string {
    const match = services.find((s) => s.name === serviceName || s.id === serviceName);
    if (!match) {
      return `echctl: unknown unit '${serviceName}'`;
    }
    if (action === 'stop' && match.id === 'solaris-pid1') {
      return 'echctl: refused — solaris-pid1 (PID 1) is protected';
    }
    handleEchelonControl(action, match.id);
    return `echctl: ${action} '${match.name}' dispatched via OMNI-SPEECH`;
  }

  function handleTogglePackage(pkgName: string, install: boolean): string {
    const found = packages.find((p) => p.name === pkgName);
    if (!found) {
      return `Error: package '${pkgName}' not found in tri-distro index`;
    }
    setPackages((prev) =>
      prev.map((p) => (p.name === pkgName ? { ...p, installed: install } : p))
    );
    const verb = install ? 'installed into /mnt/sysroot' : 'removed (LIFO transaction committed)';
    appendEvent('pkg-trifecta-db', `${pkgName} (${found.format}) ${verb}`);
    return `utility_tri_pkg: ${pkgName} ${found.version} ${verb}`;
  }

  function openConsoleWithCommand(cmd: string) {
    setPendingCommand(cmd);
    setActiveSection('console');
  }

  function openSourceFile(filePath: string) {
    setSelectedSourcePath(filePath);
    setActiveSection('source');
  }

  const activeNav = NAV_ITEMS.find((n) => n.id === activeSection) ?? NAV_ITEMS[0];

  return (
    <div className="min-h-screen bg-slate-950 text-slate-100 flex">
      {/* Desktop Sidebar */}
      <aside className="hidden lg:flex lg:flex-col w-64 shrink-0 border-r border-slate-800 bg-slate-950">
        <div className="h-14 px-5 flex items-center gap-3 border-b border-slate-800">
          <img
            src="/docs/omni-cube.svg"
            alt="Omnivault cube emblem"
            className="w-6 h-6 shrink-0"
            referrerPolicy="no-referrer"
          />
          <span className="font-display text-base font-semibold tracking-tight text-slate-100 whitespace-nowrap">
            Omnivault
          </span>
        </div>

        <nav className="flex-1 p-3 space-y-1" aria-label="Workspace sections">
          {NAV_ITEMS.map((item) => {
            const Icon = item.icon;
            const active = item.id === activeSection;
            return (
              <button
                key={item.id}
                type="button"
                onClick={() => setActiveSection(item.id)}
                className={`w-full flex items-center gap-3 px-3 py-2.5 text-sm font-medium rounded-md transition-colors cursor-pointer whitespace-nowrap ${
                  active
                    ? 'bg-slate-900 text-cyan-300'
                    : 'text-slate-400 hover:text-slate-100 hover:bg-slate-900/50'
                }`}
              >
                <Icon className="w-4 h-4 shrink-0" />
                <span>{item.label}</span>
              </button>
            );
          })}
        </nav>

        <div className="p-4 border-t border-slate-800 text-xs text-slate-500 space-y-1">
          <p className="text-slate-400 font-medium">GPLv3 · C89 / C++20</p>
          <p>Web runtime port · Node 22</p>
        </div>
      </aside>

      {/* Mobile Drawer */}
      {mobileNavOpen && (
        <div className="fixed inset-0 z-50 lg:hidden flex">
          <div className="w-64 bg-slate-950 border-r border-slate-800 flex flex-col">
            <div className="h-14 px-5 flex items-center justify-between border-b border-slate-800">
              <div className="flex items-center gap-2.5">
                <img
                  src="/docs/omni-cube.svg"
                  alt="Omnivault cube emblem"
                  className="w-6 h-6"
                  referrerPolicy="no-referrer"
                />
                <span className="font-display text-base font-semibold text-slate-100">Omnivault</span>
              </div>
              <button
                type="button"
                onClick={() => setMobileNavOpen(false)}
                className="p-1.5 text-slate-400 hover:text-slate-100 cursor-pointer"
                aria-label="Close navigation"
              >
                <X className="w-4 h-4" />
              </button>
            </div>
            <nav className="p-3 space-y-1">
              {NAV_ITEMS.map((item) => {
                const Icon = item.icon;
                const active = item.id === activeSection;
                return (
                  <button
                    key={item.id}
                    type="button"
                    onClick={() => {
                      setActiveSection(item.id);
                      setMobileNavOpen(false);
                    }}
                    className={`w-full flex items-center gap-3 px-3 py-2.5 text-sm font-medium rounded-md cursor-pointer ${
                      active ? 'bg-slate-900 text-cyan-300' : 'text-slate-400 hover:text-slate-100'
                    }`}
                  >
                    <Icon className="w-4 h-4 shrink-0" />
                    <span>{item.label}</span>
                  </button>
                );
              })}
            </nav>
          </div>
          <button
            type="button"
            className="flex-1 bg-black/60"
            aria-label="Close navigation backdrop"
            onClick={() => setMobileNavOpen(false)}
          />
        </div>
      )}

      {/* Main Content Shell */}
      <div className="flex-1 min-w-0 flex flex-col">
        {/* Top Bar (Contextual Breadcrumb + 1 Primary Action) */}
        <header className="h-14 px-5 lg:px-8 border-b border-slate-800 bg-slate-950/90 flex items-center justify-between gap-6 shrink-0">
          <div className="flex items-center gap-3 min-w-0">
            <button
              type="button"
              onClick={() => setMobileNavOpen(true)}
              className="lg:hidden p-1.5 -ml-1.5 text-slate-400 hover:text-slate-100 cursor-pointer"
              aria-label="Open navigation"
            >
              <Menu className="w-5 h-5" />
            </button>
            <div className="flex items-center gap-2 text-sm truncate">
              <span className="text-slate-400 whitespace-nowrap">Omnivault</span>
              <span className="text-slate-600" aria-hidden="true">/</span>
              <span className="font-medium text-slate-100 truncate">{activeNav.breadcrumb}</span>
            </div>
          </div>

          <button
            type="button"
            onClick={() =>
              activeSection === 'console'
                ? openSourceFile('omnivault/omni_core.c')
                : openConsoleWithCommand('omnivault --version :: service list')
            }
            className="px-3.5 py-1.5 text-xs font-medium text-slate-950 bg-cyan-400 hover:bg-cyan-300 rounded-md transition-colors whitespace-nowrap shrink-0 cursor-pointer"
          >
            {activeSection === 'console' ? 'Inspect omni_core.c' : 'Launch Console'}
          </button>
        </header>

        {/* Viewport Container */}
        <main className="flex-1 overflow-y-auto px-5 py-6 lg:px-8 lg:py-8">
          <div className="max-w-6xl mx-auto">
            {activeSection === 'overview' && (
              <OverviewView
                summary={summary}
                loadingSummary={loadingSummary}
                onRunCommand={openConsoleWithCommand}
                onOpenSourceFile={openSourceFile}
              />
            )}

            {activeSection === 'console' && (
              <ConsoleView
                pendingCommand={pendingCommand}
                onConsumePendingCommand={() => setPendingCommand(null)}
                services={services}
                onServiceAction={handleConsoleServiceAction}
                packages={packages}
                onTogglePackage={handleTogglePackage}
              />
            )}

            {activeSection === 'labs' && <Layer0LabsView />}

            {activeSection === 'echelon' && (
              <EchelonView
                services={services}
                events={events}
                onControl={handleEchelonControl}
                packages={packages}
                onTogglePackage={handleTogglePackage}
              />
            )}

            {activeSection === 'source' && (
              <SourceBrowserView initialFilePath={selectedSourcePath} />
            )}
          </div>
        </main>
      </div>
    </div>
  );
}

export default App;
