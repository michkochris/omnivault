import React, { useMemo, useState } from 'react';
import {
  computeMyersDiff,
  evaluatePrattExpression,
  formatAst,
  runRegexSearch,
} from '../engines/layer0Engines';

type LabTab = 'expr' | 'regex' | 'diff' | 'hash';

const SAMPLE_REGEX_CORPUS = `OMNI_API int omni_library_init(void);
OMNI_API const char* omni_get_version(void);
OMNI_API int omni_dispatch_call(const char *applet_name, int argc, char **argv);
static const omni_applet_t omni_applets[55];
/* Layer 0 pure C89 substrate: utility_slice, utility_arena, utility_regex */`;

const SAMPLE_DIFF_OLD = `TOOLCHAIN ?= clang
STATIC ?= 0
TLS_HYBRID ?= 0
CFLAGS = -std=c89 -Wall -Wextra -O2
LIBS = -lz -llzma`;

const SAMPLE_DIFF_NEW = `TOOLCHAIN ?= auto
STATIC ?= 0
TLS_HYBRID ?= 1
CFLAGS = -std=c89 -Wall -Wextra -Wpedantic -O3 -flto=thin
/* Clean-room internal codecs: zero external compression libs */
LIBS =`;

interface HashResult {
  source: string;
  bytes: number;
  md5: string;
  sha256: string;
  sha3_256: string;
  sha512: string;
}

export const Layer0LabsView: React.FC = () => {
  const [activeTab, setActiveTab] = useState<LabTab>('expr');

  // Pratt Expr state
  const [exprInput, setExprInput] = useState('(0xFF << 4) | (1 << 12) + 42 * 3');
  const exprResult = useMemo(() => evaluatePrattExpression(exprInput), [exprInput]);

  // Regex state
  const [regexPattern, setRegexPattern] = useState('OMNI_API\\s+[a-z_*\\s]+\\b([a-z0-9_]+)\\(');
  const [regexIgnoreCase, setRegexIgnoreCase] = useState(false);
  const [regexReplacement, setRegexReplacement] = useState('');
  const [regexCorpus, setRegexCorpus] = useState(SAMPLE_REGEX_CORPUS);
  const regexResult = useMemo(
    () => runRegexSearch(regexPattern, regexCorpus, { ignoreCase: regexIgnoreCase, replacement: regexReplacement }),
    [regexPattern, regexCorpus, regexIgnoreCase, regexReplacement]
  );

  // Myers Diff state
  const [diffOld, setDiffOld] = useState(SAMPLE_DIFF_OLD);
  const [diffNew, setDiffNew] = useState(SAMPLE_DIFF_NEW);
  const diffResult = useMemo(() => computeMyersDiff(diffOld, diffNew), [diffOld, diffNew]);

  // Hash / Digest state
  const [hashMode, setHashMode] = useState<'text' | 'file'>('text');
  const [hashText, setHashText] = useState('Omnivault Layer 0 arch-utils FIPS 202/203');
  const [hashFilePath, setHashFilePath] = useState('README.md');
  const [hashLoading, setHashLoading] = useState(false);
  const [hashError, setHashError] = useState<string | null>(null);
  const [hashResult, setHashResult] = useState<HashResult | null>(null);

  async function runDigest(e?: React.FormEvent) {
    if (e) e.preventDefault();
    setHashLoading(true);
    setHashError(null);
    try {
      const payload = hashMode === 'file' ? { filePath: hashFilePath } : { text: hashText };
      const res = await fetch('/api/hash', {
        method: 'POST',
        headers: { 'Content-Type': 'application/json' },
        body: JSON.stringify(payload),
      });
      const data = await res.json();
      if (!res.ok) {
        setHashError(data.error || 'Digest computation failed');
        setHashResult(null);
      } else {
        setHashResult(data as HashResult);
      }
    } catch (err) {
      setHashError(err instanceof Error ? err.message : 'Network error');
    } finally {
      setHashLoading(false);
    }
  }

  return (
    <div className="space-y-6">
      <div className="flex flex-col md:flex-row md:items-end justify-between gap-4">
        <div>
          <h2 className="text-lg font-semibold text-slate-100">Layer 0 Algorithm Labs</h2>
          <p className="text-sm text-slate-400">
            Interactive browser/Node ports of <code className="text-slate-300">arch-utils</code> Gen 2 primitives: Pratt expression evaluation, linear-time regex matching, Myers diff, and cryptographic digests.
          </p>
        </div>

        <div className="inline-flex items-center p-1 bg-slate-900 border border-slate-800 rounded-lg self-start">
          {(
            [
              ['expr', 'Pratt Expr'],
              ['regex', 'Pike Regex'],
              ['diff', 'Myers Diff'],
              ['hash', 'Digests (FIPS 202)'],
            ] as Array<[LabTab, string]>
          ).map(([id, label]) => (
            <button
              key={id}
              type="button"
              onClick={() => setActiveTab(id)}
              className={`px-3 py-1.5 text-xs font-medium rounded-md transition-colors whitespace-nowrap shrink-0 cursor-pointer ${
                activeTab === id
                  ? 'bg-slate-800 text-cyan-300'
                  : 'text-slate-400 hover:text-slate-200'
              }`}
            >
              {label}
            </button>
          ))}
        </div>
      </div>

      {/* TAB 1: PRATT EXPR */}
      {activeTab === 'expr' && (
        <div className="space-y-5">
          <div className="border border-slate-800 rounded-lg bg-slate-900/50 p-5 space-y-4">
            <div className="flex flex-wrap items-center justify-between gap-2">
              <label htmlFor="expr-input" className="text-xs font-medium text-slate-300">
                Expression Input · <span className="text-slate-500">utility_lexer.c + utility_expr.c</span>
              </label>
              <div className="flex items-center gap-2 text-xs">
                {[
                  '(0xFF << 4) | (1 << 12) + 42 * 3',
                  '2 ** 10 - 1',
                  '(0b1101_0010 & 0xF0) >> 4',
                  '100 >= 64 && (7 % 4 == 3)',
                ].map((preset) => (
                  <button
                    key={preset}
                    type="button"
                    onClick={() => setExprInput(preset)}
                    className="font-mono text-[11px] text-slate-400 hover:text-cyan-300 transition-colors cursor-pointer"
                  >
                    {preset}
                  </button>
                ))}
              </div>
            </div>

            <input
              id="expr-input"
              type="text"
              value={exprInput}
              onChange={(e) => setExprInput(e.target.value)}
              className="w-full px-3.5 py-2.5 bg-slate-950 border border-slate-800 rounded-md font-mono text-sm text-slate-100 focus:outline-none focus:border-cyan-500"
            />

            {exprResult.ok ? (
              <div className="grid grid-cols-1 sm:grid-cols-3 gap-4 pt-2 border-t border-slate-800">
                <div>
                  <p className="text-xs text-slate-400">Decimal Result</p>
                  <p className="mt-1 font-mono text-xl font-semibold text-cyan-300 tabular-nums">
                    {exprResult.value}
                  </p>
                </div>
                <div>
                  <p className="text-xs text-slate-400">Hexadecimal (u32)</p>
                  <p className="mt-1 font-mono text-base text-slate-200 tabular-nums">
                    {exprResult.hex ?? 'n/a'}
                  </p>
                </div>
                <div>
                  <p className="text-xs text-slate-400">Binary (u32)</p>
                  <p className="mt-1 font-mono text-sm text-slate-300 break-all tabular-nums">
                    {exprResult.binary ?? 'n/a'}
                  </p>
                </div>
              </div>
            ) : (
              <p className="text-sm text-rose-400 font-mono">Parse error: {exprResult.error}</p>
            )}
          </div>

          <div className="grid grid-cols-1 lg:grid-cols-2 gap-5">
            <div className="border border-slate-800 rounded-lg bg-slate-900/50 p-5">
              <h3 className="text-sm font-semibold text-slate-200 mb-3">
                Pull-Lexer Token Stream ({Math.max(0, exprResult.tokens.length - 1)} tokens)
              </h3>
              <div className="overflow-x-auto max-h-64 overflow-y-auto">
                <table className="w-full text-left text-xs font-mono border-collapse">
                  <thead>
                    <tr className="border-b border-slate-800 text-slate-400">
                      <th className="py-1.5 pr-3">Offset</th>
                      <th className="py-1.5 pr-3">Kind</th>
                      <th className="py-1.5">Lexeme</th>
                    </tr>
                  </thead>
                  <tbody className="divide-y divide-slate-800/60">
                    {exprResult.tokens
                      .filter((t) => t.kind !== 'EOF')
                      .map((tok, idx) => (
                        <tr key={idx}>
                          <td className="py-1.5 pr-3 text-slate-500 tabular-nums">{tok.pos}</td>
                          <td className="py-1.5 pr-3 text-cyan-400">{tok.kind}</td>
                          <td className="py-1.5 text-slate-200">{tok.lexeme}</td>
                        </tr>
                      ))}
                  </tbody>
                </table>
              </div>
            </div>

            <div className="border border-slate-800 rounded-lg bg-slate-900/50 p-5">
              <h3 className="text-sm font-semibold text-slate-200 mb-3">Pratt Precedence AST</h3>
              <pre className="p-3.5 bg-slate-950 rounded-md font-mono text-xs text-slate-300 overflow-x-auto max-h-64 overflow-y-auto">
                {exprResult.ast ? formatAst(exprResult.ast) : '(no valid AST)'}
              </pre>
            </div>
          </div>
        </div>
      )}

      {/* TAB 2: REGEX */}
      {activeTab === 'regex' && (
        <div className="space-y-5">
          <div className="border border-slate-800 rounded-lg bg-slate-900/50 p-5 space-y-4">
            <div className="grid grid-cols-1 md:grid-cols-12 gap-4">
              <div className="md:col-span-6">
                <label htmlFor="regex-pat" className="block text-xs text-slate-400 mb-1.5">
                  Pattern · <span className="text-slate-500">utility_regex.c safety guard</span>
                </label>
                <input
                  id="regex-pat"
                  type="text"
                  value={regexPattern}
                  onChange={(e) => setRegexPattern(e.target.value)}
                  className="w-full px-3 py-2 bg-slate-950 border border-slate-800 rounded-md font-mono text-sm text-slate-100 focus:outline-none focus:border-cyan-500"
                />
              </div>
              <div className="md:col-span-4">
                <label htmlFor="regex-rep" className="block text-xs text-slate-400 mb-1.5">
                  Optional sed Replacement
                </label>
                <input
                  id="regex-rep"
                  type="text"
                  value={regexReplacement}
                  onChange={(e) => setRegexReplacement(e.target.value)}
                  placeholder="Leave empty for match only"
                  className="w-full px-3 py-2 bg-slate-950 border border-slate-800 rounded-md font-mono text-sm text-slate-100 placeholder:text-slate-600 focus:outline-none focus:border-cyan-500"
                />
              </div>
              <div className="md:col-span-2 flex items-end">
                <label className="inline-flex items-center gap-2 text-xs text-slate-300 pb-2 cursor-pointer">
                  <input
                    type="checkbox"
                    checked={regexIgnoreCase}
                    onChange={(e) => setRegexIgnoreCase(e.target.checked)}
                    className="accent-cyan-400"
                  />
                  Case-insensitive (-i)
                </label>
              </div>
            </div>

            <div>
              <label htmlFor="regex-corpus" className="block text-xs text-slate-400 mb-1.5">
                Input Buffer
              </label>
              <textarea
                id="regex-corpus"
                rows={5}
                value={regexCorpus}
                onChange={(e) => setRegexCorpus(e.target.value)}
                className="w-full p-3 bg-slate-950 border border-slate-800 rounded-md font-mono text-xs text-slate-200 focus:outline-none focus:border-cyan-500"
              />
            </div>

            {!regexResult.ok ? (
              <p className="text-xs font-mono text-rose-400">{regexResult.error}</p>
            ) : (
              <div className="flex items-center gap-3 text-xs text-slate-400 tabular-nums">
                <span>
                  Matches: <strong className="text-slate-100 font-mono">{regexResult.hits.length}</strong>
                </span>
                <span>·</span>
                <span>
                  Matched Lines: <strong className="text-slate-100 font-mono">{regexResult.matchedLines} / {regexResult.totalLines}</strong>
                </span>
              </div>
            )}
          </div>

          <div className="border border-slate-800 rounded-lg bg-slate-900/50 overflow-hidden">
            <table className="w-full text-left text-xs font-mono border-collapse">
              <thead>
                <tr className="border-b border-slate-800 text-slate-400 bg-slate-900/80">
                  <th className="py-2.5 px-4">Line:Col</th>
                  <th className="py-2.5 px-4">Match Span</th>
                  <th className="py-2.5 px-4">Capture Groups</th>
                </tr>
              </thead>
              <tbody className="divide-y divide-slate-800/70">
                {regexResult.hits.length === 0 ? (
                  <tr>
                    <td colSpan={3} className="py-6 px-4 text-center text-slate-500 font-sans">
                      No matches found for the current pattern.
                    </td>
                  </tr>
                ) : (
                  regexResult.hits.map((hit, idx) => (
                    <tr key={idx}>
                      <td className="py-2 px-4 text-slate-400 tabular-nums whitespace-nowrap">
                        {hit.line}:{hit.column}
                      </td>
                      <td className="py-2 px-4 text-cyan-300">{hit.match}</td>
                      <td className="py-2 px-4 text-slate-300">
                        {hit.groups.length > 0 ? hit.groups.join(' · ') : '—'}
                      </td>
                    </tr>
                  ))
                )}
              </tbody>
            </table>
          </div>

          {regexResult.replacedText && (
            <div className="border border-slate-800 rounded-lg bg-slate-900/50 p-5">
              <h3 className="text-xs font-medium text-slate-400 mb-2">Stream Substitution Output</h3>
              <pre className="p-3 bg-slate-950 rounded font-mono text-xs text-slate-200 overflow-x-auto">
                {regexResult.replacedText}
              </pre>
            </div>
          )}
        </div>
      )}

      {/* TAB 3: MYERS DIFF */}
      {activeTab === 'diff' && (
        <div className="space-y-5">
          <div className="grid grid-cols-1 lg:grid-cols-2 gap-4">
            <div className="border border-slate-800 rounded-lg bg-slate-900/50 p-4">
              <label htmlFor="diff-a" className="block text-xs text-slate-400 mb-2">
                Original Buffer (a/buffer.orig)
              </label>
              <textarea
                id="diff-a"
                rows={7}
                value={diffOld}
                onChange={(e) => setDiffOld(e.target.value)}
                className="w-full p-3 bg-slate-950 border border-slate-800 rounded font-mono text-xs text-slate-200 focus:outline-none focus:border-cyan-500"
              />
            </div>
            <div className="border border-slate-800 rounded-lg bg-slate-900/50 p-4">
              <label htmlFor="diff-b" className="block text-xs text-slate-400 mb-2">
                Updated Buffer (b/buffer.next)
              </label>
              <textarea
                id="diff-b"
                rows={7}
                value={diffNew}
                onChange={(e) => setDiffNew(e.target.value)}
                className="w-full p-3 bg-slate-950 border border-slate-800 rounded font-mono text-xs text-slate-200 focus:outline-none focus:border-cyan-500"
              />
            </div>
          </div>

          <div className="border border-slate-800 rounded-lg bg-slate-950 overflow-hidden">
            <div className="px-4 py-2.5 border-b border-slate-800 bg-slate-900/80 flex flex-wrap items-center justify-between gap-2 text-xs tabular-nums">
              <span className="font-medium text-slate-200">
                Myers O(ND) Unified Patch · utility_diff.c
              </span>
              <div className="flex items-center gap-3 font-mono">
                <span className="text-emerald-400">+{diffResult.additions} additions</span>
                <span className="text-rose-400">-{diffResult.deletions} deletions</span>
                <span className="text-slate-400">D = {diffResult.editDistance}</span>
              </div>
            </div>

            <div className="p-3 font-mono text-xs overflow-x-auto space-y-0.5">
              {diffResult.lines.map((line, idx) => (
                <div
                  key={idx}
                  className={`flex items-baseline gap-3 px-2 py-0.5 rounded-sm ${
                    line.type === 'insert'
                      ? 'bg-emerald-500/10 text-emerald-300'
                      : line.type === 'delete'
                        ? 'bg-rose-500/10 text-rose-300'
                        : 'text-slate-400'
                  }`}
                >
                  <span className="w-7 text-right text-slate-600 select-none tabular-nums">
                    {line.oldLine ?? ''}
                  </span>
                  <span className="w-7 text-right text-slate-600 select-none tabular-nums">
                    {line.newLine ?? ''}
                  </span>
                  <span className="w-3 select-none">
                    {line.type === 'insert' ? '+' : line.type === 'delete' ? '-' : ' '}
                  </span>
                  <span className="whitespace-pre">{line.text}</span>
                </div>
              ))}
            </div>
          </div>
        </div>
      )}

      {/* TAB 4: CRYPTO DIGESTS */}
      {activeTab === 'hash' && (
        <div className="space-y-5">
          <form
            onSubmit={runDigest}
            className="border border-slate-800 rounded-lg bg-slate-900/50 p-5 space-y-4"
          >
            <div className="flex items-center justify-between gap-4">
              <div className="inline-flex items-center p-1 bg-slate-950 border border-slate-800 rounded-md">
                <button
                  type="button"
                  onClick={() => setHashMode('text')}
                  className={`px-3 py-1 text-xs font-medium rounded cursor-pointer ${
                    hashMode === 'text' ? 'bg-slate-800 text-cyan-300' : 'text-slate-400'
                  }`}
                >
                  UTF-8 Text Input
                </button>
                <button
                  type="button"
                  onClick={() => setHashMode('file')}
                  className={`px-3 py-1 text-xs font-medium rounded cursor-pointer ${
                    hashMode === 'file' ? 'bg-slate-800 text-cyan-300' : 'text-slate-400'
                  }`}
                >
                  Repository File
                </button>
              </div>

              <button
                type="submit"
                disabled={hashLoading}
                className="px-4 py-1.5 text-xs font-medium text-slate-950 bg-cyan-400 hover:bg-cyan-300 disabled:opacity-50 rounded-md transition-colors cursor-pointer whitespace-nowrap"
              >
                {hashLoading ? 'Computing...' : 'Compute Digests'}
              </button>
            </div>

            {hashMode === 'text' ? (
              <textarea
                rows={3}
                value={hashText}
                onChange={(e) => setHashText(e.target.value)}
                className="w-full p-3 bg-slate-950 border border-slate-800 rounded-md font-mono text-xs text-slate-100 focus:outline-none focus:border-cyan-500"
              />
            ) : (
              <div className="space-y-2">
                <input
                  type="text"
                  value={hashFilePath}
                  onChange={(e) => setHashFilePath(e.target.value)}
                  placeholder="e.g. omnivault/utility_keccak.c"
                  className="w-full px-3 py-2 bg-slate-950 border border-slate-800 rounded-md font-mono text-sm text-slate-100 focus:outline-none focus:border-cyan-500"
                />
                <div className="flex flex-wrap gap-3 text-xs font-mono text-slate-400">
                  {['README.md', 'docs/ABI.md', 'omnivault/omni_core.c', 'omnivault/utility_keccak.c'].map(
                    (fp) => (
                      <button
                        key={fp}
                        type="button"
                        onClick={() => setHashFilePath(fp)}
                        className="hover:text-cyan-300 cursor-pointer"
                      >
                        {fp}
                      </button>
                    )
                  )}
                </div>
              </div>
            )}

            {hashError && <p className="text-xs font-mono text-rose-400">{hashError}</p>}
          </form>

          {hashResult && (
            <div className="border border-slate-800 rounded-lg bg-slate-900/50 divide-y divide-slate-800 font-mono text-xs">
              <div className="px-5 py-3 flex items-center justify-between text-slate-400">
                <span>Source: <strong className="text-slate-200">{hashResult.source}</strong></span>
                <span className="tabular-nums">{hashResult.bytes} bytes</span>
              </div>
              {(
                [
                  ['MD5 (RFC 1321 · md5sum)', hashResult.md5],
                  ['SHA-256 (FIPS 180-4 · sha256sum)', hashResult.sha256],
                  ['SHA3-256 (FIPS 202 · utility_keccak.c)', hashResult.sha3_256],
                  ['SHA-512 (FIPS 180-4)', hashResult.sha512],
                ] as Array<[string, string]>
              ).map(([label, val]) => (
                <div key={label} className="px-5 py-3 space-y-1">
                  <p className="font-sans text-[11px] text-slate-400">{label}</p>
                  <p className="text-cyan-300 break-all select-all">{val}</p>
                </div>
              ))}
            </div>
          )}
        </div>
      )}
    </div>
  );
};
