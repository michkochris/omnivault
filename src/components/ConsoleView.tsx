import React, { useEffect, useRef, useState } from 'react';
import { Play, Trash2, CornerDownLeft } from 'lucide-react';
import {
  OMNI_APPLETS,
  OMNIVAULT_VERSION_ART,
  type EchelonService,
  type SimulatedPackage,
} from '../data/omnivaultData';
import {
  binarySearchApplet,
  evaluatePrattExpression,
  parseCommandChain,
} from '../engines/layer0Engines';

interface ConsoleEntry {
  id: number;
  command: string;
  output: string;
  exitCode: number;
  dispatchNote?: string;
}

interface ConsoleViewProps {
  pendingCommand: string | null;
  onConsumePendingCommand: () => void;
  services: EchelonService[];
  onServiceAction: (action: 'start' | 'stop' | 'restart', serviceName: string) => string;
  packages: SimulatedPackage[];
  onTogglePackage: (pkgName: string, install: boolean) => string;
}

const PRESET_COMMANDS = [
  'omnivault --version',
  'ls docs :: sha256sum README.md',
  'grep -n "Solarus" README.md ++ service tree',
  'expr "(0xFF << 4) + 128 * 3"',
  'sanitize /mnt/sysroot/../etc/passwd',
  'echctl blame :: arch-pkg list',
];

const POSIX_SIGNALS = [
  '1) SIGHUP   2) SIGINT   3) SIGQUIT  4) SIGILL   5) SIGTRAP  6) SIGABRT',
  '7) SIGBUS   8) SIGFPE   9) SIGKILL 10) SIGUSR1 11) SIGSEGV 12) SIGUSR2',
  '13) SIGPIPE 14) SIGALRM 15) SIGTERM 17) SIGCHLD 18) SIGCONT 19) SIGSTOP',
];

function sanitizePath(rawPath: string): { jailed: string; escaped: boolean } {
  const parts = rawPath.split('/').filter(Boolean);
  const stack: string[] = [];
  let escaped = false;
  for (const part of parts) {
    if (part === '.') continue;
    if (part === '..') {
      if (stack.length > 0) stack.pop();
      else escaped = true;
    } else {
      stack.push(part);
    }
  }
  return { jailed: '/' + stack.join('/'), escaped };
}

export const ConsoleView: React.FC<ConsoleViewProps> = ({
  pendingCommand,
  onConsumePendingCommand,
  services,
  onServiceAction,
  packages,
  onTogglePackage,
}) => {
  const [input, setInput] = useState('');
  const [running, setRunning] = useState(false);
  const [history, setHistory] = useState<string[]>([]);
  const [historyIdx, setHistoryIdx] = useState<number>(-1);
  const [suggestions, setSuggestions] = useState<string[]>([]);
  const [entries, setEntries] = useState<ConsoleEntry[]>([
    {
      id: 1,
      command: 'omnivault --version',
      output: OMNIVAULT_VERSION_ART,
      exitCode: 0,
      dispatchNote: 'Direct dispatch · Type "help" or press Tab for 55-applet completion',
    },
  ]);

  const scrollRef = useRef<HTMLDivElement | null>(null);
  const inputRef = useRef<HTMLInputElement | null>(null);
  const nextId = useRef(2);

  useEffect(() => {
    if (scrollRef.current) {
      scrollRef.current.scrollTop = scrollRef.current.scrollHeight;
    }
  }, [entries]);

  async function executeSingleSegment(
    appletName: string,
    args: string[]
  ): Promise<{ output: string; exitCode: number; note: string }> {
    if (appletName === 'clear') {
      return { output: '__CLEAR__', exitCode: 0, note: 'Console cleared' };
    }

    if (appletName === 'help' || appletName === '--help' || (appletName === 'omnivault' && (args.length === 0 || args[0] === '--help'))) {
      return {
        output: [
          'Usage: omnivault [applet [args]...] [:: applet2...] [++ applet3...]',
          '',
          'Interactive Web Runtime Commands:',
          '  omnivault --version          Print authentic ASCII cube banner',
          '  ls [dir]                     List real repository files (omnivault, docs)',
          '  cat [-n] <path>              Read a real file from the repository',
          '  grep / egrep / fgrep <q>     Search across repository C89/C++20/doc files',
          '  md5sum / sha256sum <path>    Compute real cryptographic digest via Node crypto',
          '  expr "<expression>"          Evaluate expression via Layer 0 Pratt parser',
          '  sanitize <path>              Run utility_defensive path canonicalization check',
          '  service / echctl <cmd>       Inspect or control Echelon Titan DAG (list, tree, blame, start, stop, restart)',
          '  deb-pkg / rpm-pkg / arch-pkg Manage simulated Tri-Distro package registry (list, install <pkg>, remove <pkg>)',
          '  kill -l                      List POSIX signal table',
          '  clear                        Clear console output',
        ].join('\n'),
        exitCode: 0,
        note: 'Built-in help',
      };
    }

    if (appletName === 'omnivault' && (args[0] === '--version' || args[0] === '-v')) {
      return { output: OMNIVAULT_VERSION_ART, exitCode: 0, note: 'omni_print_version()' };
    }

    if (appletName === 'expr') {
      const exprText = args.join(' ');
      if (!exprText) return { output: 'expr: missing expression', exitCode: 1, note: 'utility_expr' };
      const res = evaluatePrattExpression(exprText);
      if (!res.ok) return { output: `expr: ${res.error}`, exitCode: 1, note: 'utility_expr' };
      const extras = [res.hex, res.binary].filter(Boolean).join('  ');
      return {
        output: extras ? `${res.value}   (${extras})` : String(res.value),
        exitCode: 0,
        note: `utility_expr · ${res.tokens.length - 1} tokens`,
      };
    }

    if (appletName === 'deb-pkg' || appletName === 'rpm-pkg' || appletName === 'arch-pkg' || appletName === 'runepkg' || appletName === 'util_dvf' || appletName === 'pacfiend') {
      const distroMap: Record<string, 'debian' | 'fedora' | 'arch'> = {
        'deb-pkg': 'debian',
        runepkg: 'debian',
        'rpm-pkg': 'fedora',
        util_dvf: 'fedora',
        'arch-pkg': 'arch',
        pacfiend: 'arch',
      };
      const targetDistro = distroMap[appletName];
      const sub = args[0] || 'list';
      if (sub === 'list') {
        const rows = packages
          .filter((p) => p.distro === targetDistro)
          .map((p) => `${p.installed ? '[installed]' : '[available]'}  ${p.name.padEnd(24)} ${p.version.padEnd(14)} ${p.format}`);
        return {
          output: `utility_tri_repo_ops_t (${targetDistro.toUpperCase()}):\n${rows.join('\n')}`,
          exitCode: 0,
          note: `Layer 2 · ${appletName}`,
        };
      }
      if ((sub === 'install' || sub === 'remove') && args[1]) {
        const msg = onTogglePackage(args[1], sub === 'install');
        return { output: msg, exitCode: msg.startsWith('Error') ? 1 : 0, note: `Layer 2 · ${appletName}` };
      }
      return {
        output: `Usage: ${appletName} [list | install <pkg> | remove <pkg>]`,
        exitCode: 0,
        note: `Layer 2 · ${appletName}`,
      };
    }

    const { applet, steps } = binarySearchApplet(appletName);
    const lookupNote = applet
      ? `.rodata bsearch: ${steps} steps → ${applet.handler} (${applet.moduleFile})`
      : `.rodata bsearch: ${steps} steps (not registered)`;

    if (!applet) {
      return {
        output: `omnivault: unknown applet '${appletName}'. Run 'help' to see available commands.`,
        exitCode: 127,
        note: lookupNote,
      };
    }

    if (appletName === 'ls') {
      const target = args.find((a) => !a.startsWith('-')) || '';
      const res = await fetch(`/api/repo/files?q=${encodeURIComponent(target)}`);
      const data = (await res.json()) as { files: Array<{ path: string; size: number; language: string }> };
      const shown = data.files.slice(0, 28);
      const lines = shown.map(
        (f) => `${String(f.size).padStart(8)} B   ${f.language.padEnd(12)}  ${f.path}`
      );
      if (data.files.length > shown.length) {
        lines.push(`... and ${data.files.length - shown.length} more files (open Source Browser to inspect all)`);
      }
      return { output: lines.join('\n') || '(no matching files)', exitCode: 0, note: lookupNote };
    }

    if (appletName === 'cat' || appletName === 'less' || appletName === 'more') {
      const numbered = args.includes('-n');
      const filePath = args.find((a) => !a.startsWith('-')) || 'README.md';
      const res = await fetch(`/api/repo/file?path=${encodeURIComponent(filePath)}`);
      if (!res.ok) {
        return { output: `${appletName}: ${filePath}: No such repository file`, exitCode: 1, note: lookupNote };
      }
      const data = (await res.json()) as { content: string; lines: number };
      const allLines = data.content.split('\n');
      const slice = allLines.slice(0, 35);
      const formatted = slice
        .map((line, i) => (numbered ? `${String(i + 1).padStart(4)}  ${line}` : line))
        .join('\n');
      const tail = allLines.length > 35 ? `\n... [truncated at 35 of ${allLines.length} lines]` : '';
      return { output: formatted + tail, exitCode: 0, note: lookupNote };
    }

    if (appletName === 'grep' || appletName === 'egrep' || appletName === 'fgrep') {
      const positional = args.filter((a) => !a.startsWith('-'));
      const query = positional[0];
      const fileFilter = positional[1];
      if (!query) {
        return { output: `${appletName}: missing search pattern`, exitCode: 1, note: lookupNote };
      }
      const res = await fetch(`/api/repo/search?q=${encodeURIComponent(query)}`);
      const data = (await res.json()) as {
        matches: Array<{ path: string; line: number; text: string }>;
      };
      const filtered = fileFilter
        ? data.matches.filter((m) => m.path.includes(fileFilter))
        : data.matches;
      const lines = filtered.slice(0, 20).map((m) => `${m.path}:${m.line}: ${m.text}`);
      return {
        output: lines.length > 0 ? lines.join('\n') : `(no matches for "${query}")`,
        exitCode: lines.length > 0 ? 0 : 1,
        note: lookupNote,
      };
    }

    if (appletName === 'md5sum' || appletName === 'sha256sum') {
      const target = args.find((a) => !a.startsWith('-')) || 'README.md';
      const res = await fetch('/api/hash', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify({ filePath: target }),
      });
      if (!res.ok) {
        return { output: `${appletName}: ${target}: Cannot open repository file`, exitCode: 1, note: lookupNote };
      }
      const data = (await res.json()) as { md5: string; sha256: string; source: string };
      const digest = appletName === 'md5sum' ? data.md5 : data.sha256;
      return { output: `${digest}  ${data.source}`, exitCode: 0, note: lookupNote };
    }

    if (appletName === 'sanitize') {
      const target = args[0] || '/mnt/sysroot/../etc/passwd';
      const { jailed, escaped } = sanitizePath(target);
      return {
        output: [
          `Input path:     ${target}`,
          `Canonical path: ${jailed}`,
          `Jail verdict:   ${escaped ? 'BLOCKED (parent traversal attempt neutralized)' : 'SAFE (contained within target root)'}`,
        ].join('\n'),
        exitCode: escaped ? 1 : 0,
        note: lookupNote,
      };
    }

    if (appletName === 'service' || appletName === 'echctl') {
      const sub = args[0] || 'list';
      if (sub === 'list' || sub === 'status' || sub === 'hud') {
        const header = 'UNIT                  TIER          PID    STATE       BOOT   SHM';
        const rows = services.map(
          (s) =>
            `${s.name.padEnd(21)} ${s.tier.padEnd(13)} ${String(s.pid ?? '—').padEnd(6)} ${s.state.padEnd(11)} ${String(s.bootMs + 'ms').padEnd(6)} ${s.shmSlot}`
        );
        return { output: [header, '-'.repeat(header.length), ...rows].join('\n'), exitCode: 0, note: lookupNote };
      }
      if (sub === 'tree') {
        const lines = services.map((s) => {
          const deps = s.deps.length > 0 ? ` ← depends on [${s.deps.join(', ')}]` : ' (PID 1 root)';
          return `${s.name} [${s.state}]${deps}`;
        });
        return { output: lines.join('\n'), exitCode: 0, note: lookupNote };
      }
      if (sub === 'blame') {
        const sorted = [...services].sort((a, b) => b.bootMs - a.bootMs);
        const lines = sorted.map((s) => `${String(s.bootMs).padStart(4)}ms  ${s.name} (${s.tier})`);
        return { output: lines.join('\n'), exitCode: 0, note: lookupNote };
      }
      if ((sub === 'start' || sub === 'stop' || sub === 'restart') && args[1]) {
        const msg = onServiceAction(sub, args[1]);
        return { output: msg, exitCode: msg.startsWith('echctl: unknown') ? 1 : 0, note: lookupNote };
      }
      return {
        output: `Usage: ${appletName} [list | tree | blame | status | start <unit> | stop <unit> | restart <unit>]`,
        exitCode: 0,
        note: lookupNote,
      };
    }

    if (appletName === 'kill') {
      if (args.includes('-l') || args.length === 0) {
        return { output: POSIX_SIGNALS.join('\n'), exitCode: 0, note: lookupNote };
      }
      return { output: `kill: simulated signal dispatch to ${args.join(' ')} (browser sandbox)`, exitCode: 0, note: lookupNote };
    }

    if (appletName === 'omniash' || appletName === 'sh') {
      return {
        output: `omniash (POSIX C89/C++20 shell): active in web workbench.\nRun chained commands with '::' (sequence) or '++' (AND), or inspect omnivault/omni_nebula.cc.`,
        exitCode: 0,
        note: lookupNote,
      };
    }

    return {
      output: [
        `Applet '${applet.name}' resolved in .rodata registry.`,
        `Handler: ${applet.handler}  |  Source: ${applet.moduleFile}`,
        `Flags:   ${applet.flags.length > 0 ? applet.flags.join(' ') : '(positional)'}`,
        `Note:    Kernel/native Linux syscall execution requires a Linux host build; web workbench simulates CLI dispatch and inspects source.`,
      ].join('\n'),
      exitCode: 0,
      note: lookupNote,
    };
  }

  async function runLine(rawLine: string) {
    const trimmed = rawLine.trim();
    if (!trimmed) return;

    setRunning(true);
    setSuggestions([]);
    setHistory((prev) => [trimmed, ...prev.slice(0, 39)]);
    setHistoryIdx(-1);

    const segments = parseCommandChain(trimmed);
    const outBlocks: string[] = [];
    const notes: string[] = [];
    let lastExit = 0;

    for (let i = 0; i < segments.length; i++) {
      const seg = segments[i];
      const res = await executeSingleSegment(seg.appletName, seg.args);
      if (res.output === '__CLEAR__') {
        setEntries([]);
        setRunning(false);
        return;
      }

      if (segments.length > 1) {
        outBlocks.push(`[chain ${i + 1}/${segments.length}: ${seg.tokens.join(' ')}]\n${res.output}`);
      } else {
        outBlocks.push(res.output);
      }
      notes.push(res.note);
      lastExit = res.exitCode;

      if (seg.nextOp === 'AND' && lastExit !== 0) {
        outBlocks.push(`(chain halted: '++' short-circuited on exit code ${lastExit})`);
        break;
      }
    }

    setEntries((prev) => [
      ...prev,
      {
        id: nextId.current++,
        command: trimmed,
        output: outBlocks.join('\n\n'),
        exitCode: lastExit,
        dispatchNote: notes.join('  →  '),
      },
    ]);
    setRunning(false);
  }

  useEffect(() => {
    if (pendingCommand) {
      setInput(pendingCommand);
      void runLine(pendingCommand);
      onConsumePendingCommand();
    }
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [pendingCommand]);

  function handleTabComplete() {
    const parts = input.split(/\s+/);
    const last = parts[parts.length - 1] ?? '';

    if (parts.length <= 1) {
      const matches = OMNI_APPLETS.map((a) => a.name).filter((n) => n.startsWith(last));
      if (matches.length === 1) {
        setInput(`${matches[0]} `);
        setSuggestions([]);
      } else {
        setSuggestions(matches.slice(0, 14));
      }
      return;
    }

    const activeAppletName = parts[0] === 'omnivault' ? parts[1] : parts[0];
    const { applet } = binarySearchApplet(activeAppletName);
    if (applet && applet.flags.length > 0) {
      const matches = applet.flags.filter((f) => f.startsWith(last));
      if (matches.length === 1) {
        parts[parts.length - 1] = matches[0];
        setInput(parts.join(' ') + ' ');
        setSuggestions([]);
      } else {
        setSuggestions(matches);
      }
    }
  }

  function handleKeyDown(e: React.KeyboardEvent<HTMLInputElement>) {
    if (e.key === 'Tab') {
      e.preventDefault();
      handleTabComplete();
    } else if (e.key === 'ArrowUp') {
      e.preventDefault();
      if (history.length > 0) {
        const next = Math.min(historyIdx + 1, history.length - 1);
        setHistoryIdx(next);
        setInput(history[next]);
      }
    } else if (e.key === 'ArrowDown') {
      e.preventDefault();
      if (historyIdx > 0) {
        const next = historyIdx - 1;
        setHistoryIdx(next);
        setInput(history[next]);
      } else {
        setHistoryIdx(-1);
        setInput('');
      }
    }
  }

  function handleSubmit(e: React.FormEvent) {
    e.preventDefault();
    const cmd = input;
    setInput('');
    void runLine(cmd);
  }

  return (
    <div className="space-y-5">
      <div className="flex flex-col md:flex-row md:items-end justify-between gap-3">
        <div>
          <h2 className="text-lg font-semibold text-slate-100">
            Multi-Call Command Console
          </h2>
          <p className="text-sm text-slate-400">
            Executes Omnivault&rsquo;s binary-search dispatcher and <code className="text-slate-300">::</code> / <code className="text-slate-300">++</code> chain slicer over real repository files, Node crypto digests, Pratt expressions, and live Echelon service state.
          </p>
        </div>

        <button
          type="button"
          onClick={() => setEntries([])}
          className="inline-flex items-center gap-1.5 px-3 py-1.5 text-xs font-medium text-slate-300 hover:text-slate-100 bg-slate-900 border border-slate-800 rounded-md transition-colors whitespace-nowrap shrink-0 cursor-pointer"
        >
          <Trash2 className="w-3.5 h-3.5" />
          Clear Output
        </button>
      </div>

      {/* Preset Command Bar */}
      <div className="flex flex-wrap items-center gap-2">
        <span className="text-xs text-slate-500 mr-1">Examples:</span>
        {PRESET_COMMANDS.map((cmd) => (
          <button
            key={cmd}
            type="button"
            onClick={() => void runLine(cmd)}
            className="px-2.5 py-1 text-xs font-mono text-slate-300 hover:text-cyan-300 bg-slate-900 hover:bg-slate-800 border border-slate-800 rounded transition-colors cursor-pointer whitespace-nowrap"
          >
            {cmd}
          </button>
        ))}
      </div>

      {/* Terminal Output Viewport */}
      <div className="border border-slate-800 rounded-lg bg-slate-950 overflow-hidden flex flex-col">
        <div
          ref={scrollRef}
          onClick={() => inputRef.current?.focus()}
          className="p-5 h-[440px] overflow-y-auto font-mono text-xs sm:text-[13px] leading-relaxed space-y-5"
        >
          {entries.length === 0 ? (
            <p className="text-slate-500">
              Console cleared. Enter an applet command or click an example above.
            </p>
          ) : (
            entries.map((entry) => (
              <div key={entry.id} className="space-y-1.5">
                <div className="flex items-center justify-between gap-4">
                  <div className="text-slate-100">
                    <span className="text-cyan-400 select-none">omniash$ </span>
                    <span>{entry.command}</span>
                  </div>
                  <span
                    className={`text-[11px] tabular-nums shrink-0 ${
                      entry.exitCode === 0 ? 'text-emerald-400' : 'text-rose-400'
                    }`}
                  >
                    exit {entry.exitCode}
                  </span>
                </div>
                {entry.dispatchNote && (
                  <p className="text-[11px] text-slate-500">{entry.dispatchNote}</p>
                )}
                <pre className="whitespace-pre-wrap break-words text-slate-300 pl-3 border-l border-slate-800">
                  {entry.output}
                </pre>
              </div>
            ))
          )}
        </div>

        {suggestions.length > 0 && (
          <div className="px-5 py-2 border-t border-slate-800 bg-slate-900/80 text-xs font-mono text-slate-400 flex flex-wrap gap-x-4 gap-y-1">
            <span className="text-slate-500">Completions:</span>
            {suggestions.map((s) => (
              <button
                key={s}
                type="button"
                onClick={() => {
                  const parts = input.split(/\s+/);
                  parts[parts.length - 1] = s;
                  setInput(parts.join(' ') + ' ');
                  setSuggestions([]);
                  inputRef.current?.focus();
                }}
                className="text-cyan-300 hover:underline cursor-pointer"
              >
                {s}
              </button>
            ))}
          </div>
        )}

        <form
          onSubmit={handleSubmit}
          className="flex items-center gap-3 px-4 py-3 border-t border-slate-800 bg-slate-900/70"
        >
          <span className="font-mono text-xs text-cyan-400 select-none shrink-0">omniash$</span>
          <input
            ref={inputRef}
            type="text"
            value={input}
            onChange={(e) => setInput(e.target.value)}
            onKeyDown={handleKeyDown}
            placeholder="Type a command (e.g. grep Solarus README.md :: service list) — Tab to complete"
            className="flex-1 bg-transparent font-mono text-sm text-slate-100 placeholder:text-slate-500 focus:outline-none"
            disabled={running}
          />
          <button
            type="submit"
            disabled={running || !input.trim()}
            className="inline-flex items-center gap-1.5 px-3.5 py-1.5 text-xs font-medium text-slate-950 bg-cyan-400 hover:bg-cyan-300 disabled:opacity-40 rounded-md transition-colors whitespace-nowrap shrink-0 cursor-pointer"
          >
            {running ? <Play className="w-3.5 h-3.5" /> : <CornerDownLeft className="w-3.5 h-3.5" />}
            Run
          </button>
        </form>
      </div>
    </div>
  );
};
