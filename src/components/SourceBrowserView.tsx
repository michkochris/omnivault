import React, { useEffect, useState } from 'react';
import { Search, FileText, Copy, Check } from 'lucide-react';

interface RepoFileItem {
  path: string;
  name: string;
  dir: string;
  ext: string;
  size: number;
  category: string;
  language: string;
}

interface LoadedFile {
  path: string;
  size: number;
  lines: number;
  category: string;
  language: string;
  sha256: string;
  truncated: boolean;
  content: string;
}

interface SearchMatch {
  path: string;
  line: number;
  text: string;
}

interface SourceBrowserViewProps {
  initialFilePath: string;
}

const QUICK_FILES = [
  'README.md',
  'docs/API.md',
  'docs/ABI.md',
  'omnivault/omni_core.c',
  'omnivault/omni_solaris.c',
  'omnivault/omni_titan.cc',
  'omnivault/Makefile',
];

export const SourceBrowserView: React.FC<SourceBrowserViewProps> = ({ initialFilePath }) => {
  const [files, setFiles] = useState<RepoFileItem[]>([]);
  const [categoryFilter, setCategoryFilter] = useState<string>('all');
  const [fileQuery, setFileQuery] = useState('');
  const [selectedPath, setSelectedPath] = useState(initialFilePath || 'README.md');
  const [loadedFile, setLoadedFile] = useState<LoadedFile | null>(null);
  const [loadingFile, setLoadingFile] = useState(false);
  const [fileError, setFileError] = useState<string | null>(null);

  // Full-text grep search
  const [grepQuery, setGrepQuery] = useState('');
  const [grepMatches, setGrepMatches] = useState<SearchMatch[] | null>(null);
  const [searching, setSearching] = useState(false);
  const [copied, setCopied] = useState(false);

  useEffect(() => {
    if (initialFilePath) {
      setSelectedPath(initialFilePath);
    }
  }, [initialFilePath]);

  useEffect(() => {
    let active = true;
    fetch('/api/repo/files')
      .then((r) => r.json())
      .then((data: { files: RepoFileItem[] }) => {
        if (active) setFiles(data.files || []);
      })
      .catch(() => {
        if (active) setFiles([]);
      });
    return () => {
      active = false;
    };
  }, []);

  useEffect(() => {
    if (!selectedPath) return;
    let active = true;
    setLoadingFile(true);
    setFileError(null);
    fetch(`/api/repo/file?path=${encodeURIComponent(selectedPath)}`)
      .then(async (r) => {
        const data = await r.json();
        if (!r.ok) throw new Error(data.error || 'Unable to load file');
        return data as LoadedFile;
      })
      .then((data) => {
        if (active) setLoadedFile(data);
      })
      .catch((err: unknown) => {
        if (active) {
          setLoadedFile(null);
          setFileError(err instanceof Error ? err.message : 'Unable to read file');
        }
      })
      .finally(() => {
        if (active) setLoadingFile(false);
      });
    return () => {
      active = false;
    };
  }, [selectedPath]);

  const categories = Array.from(new Set(files.map((f) => f.category))).sort();

  const visibleFiles = files.filter((f) => {
    if (categoryFilter !== 'all' && f.category !== categoryFilter) return false;
    if (fileQuery.trim()) {
      const q = fileQuery.trim().toLowerCase();
      return f.path.toLowerCase().includes(q) || f.language.toLowerCase().includes(q);
    }
    return true;
  });

  async function runGrep(e: React.FormEvent) {
    e.preventDefault();
    const q = grepQuery.trim();
    if (q.length < 2) {
      setGrepMatches(null);
      return;
    }
    setSearching(true);
    try {
      const res = await fetch(`/api/repo/search?q=${encodeURIComponent(q)}`);
      const data = (await res.json()) as { matches: SearchMatch[] };
      setGrepMatches(data.matches || []);
    } finally {
      setSearching(false);
    }
  }

  function handleCopy() {
    if (!loadedFile) return;
    void navigator.clipboard.writeText(loadedFile.content);
    setCopied(true);
    setTimeout(() => setCopied(false), 1600);
  }

  return (
    <div className="space-y-5">
      <div className="flex flex-col md:flex-row md:items-end justify-between gap-3">
        <div>
          <h2 className="text-lg font-semibold text-slate-100">Source &amp; Documentation Explorer</h2>
          <p className="text-sm text-slate-400">
            Read-only live access to the original C89/C++20 codebase, Makefiles, test suites, and ABI/API documentation.
          </p>
        </div>

        <form onSubmit={runGrep} className="flex items-center gap-2 w-full md:w-96">
          <div className="relative flex-1">
            <Search className="w-4 h-4 text-slate-500 absolute left-3 top-1/2 -translate-y-1/2 pointer-events-none" />
            <input
              type="text"
              value={grepQuery}
              onChange={(e) => setGrepQuery(e.target.value)}
              placeholder="Grep symbol across codebase..."
              className="w-full pl-9 pr-3 py-1.5 text-sm bg-slate-900 border border-slate-800 rounded-md text-slate-100 placeholder:text-slate-500 focus:outline-none focus:border-cyan-500"
            />
          </div>
          <button
            type="submit"
            disabled={searching || grepQuery.trim().length < 2}
            className="px-3.5 py-1.5 text-xs font-medium text-slate-950 bg-cyan-400 hover:bg-cyan-300 disabled:opacity-40 rounded-md transition-colors cursor-pointer whitespace-nowrap"
          >
            {searching ? 'Searching...' : 'Search'}
          </button>
        </form>
      </div>

      {/* Quick jump shortcuts */}
      <div className="flex flex-wrap items-center gap-x-4 gap-y-1 text-xs">
        <span className="text-slate-500">Key files:</span>
        {QUICK_FILES.map((fp) => (
          <button
            key={fp}
            type="button"
            onClick={() => {
              setSelectedPath(fp);
              setGrepMatches(null);
            }}
            className={`font-mono transition-colors cursor-pointer ${
              selectedPath === fp ? 'text-cyan-300 underline underline-offset-4' : 'text-slate-400 hover:text-slate-200'
            }`}
          >
            {fp}
          </button>
        ))}
      </div>

      {/* Grep results panel when active */}
      {grepMatches !== null && (
        <div className="border border-slate-800 rounded-lg bg-slate-900/60 overflow-hidden">
          <div className="px-4 py-2.5 border-b border-slate-800 flex items-center justify-between text-xs">
            <span className="text-slate-300 tabular-nums">
              Grep results for <code className="text-cyan-300">&ldquo;{grepQuery}&rdquo;</code> — {grepMatches.length} matches
            </span>
            <button
              type="button"
              onClick={() => setGrepMatches(null)}
              className="text-slate-400 hover:text-slate-200 cursor-pointer"
            >
              Dismiss
            </button>
          </div>
          <div className="max-h-52 overflow-y-auto divide-y divide-slate-800/70 font-mono text-xs">
            {grepMatches.length === 0 ? (
              <p className="p-4 text-slate-500 font-sans">No matching lines found.</p>
            ) : (
              grepMatches.map((m, idx) => (
                <button
                  key={idx}
                  type="button"
                  onClick={() => setSelectedPath(m.path)}
                  className="w-full text-left px-4 py-2 hover:bg-slate-800/60 flex items-baseline gap-3 cursor-pointer"
                >
                  <span className="text-cyan-400 shrink-0 tabular-nums">
                    {m.path}:{m.line}
                  </span>
                  <span className="text-slate-300 truncate">{m.text}</span>
                </button>
              ))
            )}
          </div>
        </div>
      )}

      {/* Main Split: File Tree + Code Viewer */}
      <div className="grid grid-cols-1 lg:grid-cols-12 border border-slate-800 rounded-lg bg-slate-900/50 overflow-hidden min-h-[540px]">
        {/* Left File List */}
        <div className="lg:col-span-4 border-b lg:border-b-0 lg:border-r border-slate-800 flex flex-col">
          <div className="p-3 border-b border-slate-800 space-y-2">
            <input
              type="text"
              value={fileQuery}
              onChange={(e) => setFileQuery(e.target.value)}
              placeholder={`Filter ${files.length} files...`}
              className="w-full px-3 py-1.5 text-xs bg-slate-950 border border-slate-800 rounded text-slate-100 placeholder:text-slate-500 focus:outline-none focus:border-cyan-500"
            />
            <select
              aria-label="Filter files by category"
              value={categoryFilter}
              onChange={(e) => setCategoryFilter(e.target.value)}
              className="w-full px-2.5 py-1.5 text-xs bg-slate-950 border border-slate-800 rounded text-slate-300 focus:outline-none focus:border-cyan-500"
            >
              <option value="all">All Categories ({files.length})</option>
              {categories.map((c) => (
                <option key={c} value={c}>
                  {c}
                </option>
              ))}
            </select>
          </div>

          <div className="flex-1 max-h-[480px] overflow-y-auto divide-y divide-slate-800/50">
            {visibleFiles.map((f) => {
              const active = f.path === selectedPath;
              return (
                <button
                  key={f.path}
                  type="button"
                  onClick={() => setSelectedPath(f.path)}
                  className={`w-full text-left px-3.5 py-2.5 transition-colors cursor-pointer ${
                    active ? 'bg-slate-800 text-cyan-300' : 'hover:bg-slate-800/40 text-slate-300'
                  }`}
                >
                  <div className="flex items-center justify-between gap-2">
                    <span className="font-mono text-xs truncate">{f.name}</span>
                    <span className="font-mono text-[11px] text-slate-500 tabular-nums shrink-0">
                      {f.language}
                    </span>
                  </div>
                  <p className="text-[11px] text-slate-500 truncate mt-0.5">{f.path}</p>
                </button>
              );
            })}
          </div>
        </div>

        {/* Right File Viewer */}
        <div className="lg:col-span-8 flex flex-col bg-slate-950">
          <div className="px-4 py-3 border-b border-slate-800 bg-slate-900/70 flex flex-wrap items-center justify-between gap-3">
            <div className="min-w-0">
              <div className="flex items-center gap-2">
                <FileText className="w-4 h-4 text-slate-400 shrink-0" />
                <span className="font-mono text-sm font-medium text-slate-100 truncate">
                  {selectedPath}
                </span>
              </div>
              {loadedFile && (
                <p className="text-[11px] text-slate-400 mt-0.5 font-mono tabular-nums truncate">
                  {loadedFile.language} · {loadedFile.lines} lines · {loadedFile.size.toLocaleString()} bytes · SHA-256 {loadedFile.sha256.slice(0, 16)}…
                </p>
              )}
            </div>

            <button
              type="button"
              disabled={!loadedFile}
              onClick={handleCopy}
              className="inline-flex items-center gap-1.5 px-3 py-1.5 text-xs font-medium text-slate-300 hover:text-slate-100 bg-slate-900 border border-slate-800 rounded transition-colors cursor-pointer shrink-0"
            >
              {copied ? <Check className="w-3.5 h-3.5 text-emerald-400" /> : <Copy className="w-3.5 h-3.5" />}
              {copied ? 'Copied' : 'Copy Source'}
            </button>
          </div>

          <div className="flex-1 max-h-[500px] overflow-auto p-4">
            {loadingFile ? (
              <p className="text-xs font-mono text-slate-500">Loading {selectedPath}…</p>
            ) : fileError ? (
              <p className="text-xs font-mono text-rose-400">{fileError}</p>
            ) : loadedFile ? (
              <pre className="font-mono text-xs leading-relaxed text-slate-300">
                {loadedFile.content.split('\n').map((line, i) => (
                  <div key={i} className="flex gap-4 hover:bg-slate-900/80 px-1 rounded-sm">
                    <span className="w-10 text-right text-slate-600 select-none shrink-0 tabular-nums">
                      {i + 1}
                    </span>
                    <span className="whitespace-pre">{line}</span>
                  </div>
                ))}
              </pre>
            ) : null}
          </div>
        </div>
      </div>
    </div>
  );
};
