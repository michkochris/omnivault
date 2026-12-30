import express from 'express';
import type { Request, Response } from 'express';
import fs from 'node:fs/promises';
import path from 'node:path';
import crypto from 'node:crypto';
import { fileURLToPath } from 'node:url';

const __filename = fileURLToPath(import.meta.url);
const __dirname = path.dirname(__filename);
const REPO_ROOT = __dirname;
const PORT = Number(process.env.PORT) || 3000;

interface RepoFileEntry {
  path: string;
  name: string;
  dir: string;
  ext: string;
  size: number;
  category: string;
  language: string;
}

const ALLOWED_ROOT_FILES = new Set(['README.md', 'LICENSE']);
const ALLOWED_ROOT_DIRS = ['omnivault', 'docs'];

function classifyFile(relPath: string): { category: string; language: string } {
  const name = path.basename(relPath);
  const ext = path.extname(name).toLowerCase();

  let language = 'text';
  if (ext === '.c') language = 'C89';
  else if (ext === '.cc' || ext === '.hpp') language = 'C++20';
  else if (ext === '.h') language = 'C/C++ Header';
  else if (ext === '.sh') language = 'Shell';
  else if (ext === '.md') language = 'Markdown';
  else if (ext === '.svg') language = 'SVG';
  else if (name.startsWith('Makefile')) language = 'Makefile';

  if (relPath.startsWith('docs/') || relPath === 'README.md' || relPath === 'LICENSE') {
    return { category: 'Documentation & Brand', language };
  }
  if (name.startsWith('test_') || relPath.includes('ztestsuite') || name.includes('proof')) {
    return { category: 'Tests & Verification', language };
  }
  if (name.startsWith('utility_') || name === 'arch_utils_main.c' || name === 'Makefile.arch-utils') {
    return { category: 'Layer 0 · arch-utils', language };
  }
  if (
    name.startsWith('runepkg') ||
    name.startsWith('runas') ||
    name.startsWith('util_dvf') ||
    name.startsWith('pacfiend') ||
    name.startsWith('crackpkg') ||
    name.includes('runepkg') ||
    name.includes('pacfiend') ||
    name.includes('util_dvf')
  ) {
    return { category: 'Layer 2 · Package Trifecta', language };
  }
  if (name.includes('echelon') || name === 'omni_solaris.c' || name === 'omni_titan.cc') {
    return { category: 'Layer 4 · Echelon /INIT', language };
  }
  if (ext === '.cc' || ext === '.hpp') {
    return { category: 'Layer 3 · C++20 FFI', language };
  }
  if (name.startsWith('omni_') || name === 'omnivault.h' || name === 'omnibox.h' || name === 'Makefile') {
    return { category: 'Layer 1 · Omnivault Core', language };
  }
  if (relPath.includes('ztext-files') || relPath.includes('zuseful-text-file-clobber')) {
    return { category: 'Design Specs & Notes', language };
  }
  return { category: 'Build & Tooling', language };
}

function resolveSafeRepoPath(requestedPath: string): string | null {
  if (!requestedPath || typeof requestedPath !== 'string') return null;
  const cleaned = requestedPath.replace(/\\/g, '/').replace(/^\/+/, '');
  if (cleaned.includes('..') || cleaned.includes('\0')) return null;

  const isAllowedRootFile = ALLOWED_ROOT_FILES.has(cleaned);
  const isAllowedDir = ALLOWED_ROOT_DIRS.some(
    (dir) => cleaned === dir || cleaned.startsWith(`${dir}/`)
  );
  if (!isAllowedRootFile && !isAllowedDir) return null;

  const resolved = path.resolve(REPO_ROOT, cleaned);
  if (!resolved.startsWith(REPO_ROOT + path.sep) && resolved !== REPO_ROOT) {
    return null;
  }
  return resolved;
}

async function walkDir(dirRel: string, acc: RepoFileEntry[]): Promise<void> {
  const absDir = path.join(REPO_ROOT, dirRel);
  let entries;
  try {
    entries = await fs.readdir(absDir, { withFileTypes: true });
  } catch {
    return;
  }

  for (const entry of entries) {
    const childRel = path.posix.join(dirRel, entry.name);
    if (entry.isDirectory()) {
      if (entry.name.startsWith('.') || entry.name === '_install' || entry.name === 'node_modules') {
        continue;
      }
      await walkDir(childRel, acc);
    } else if (entry.isFile()) {
      try {
        const stat = await fs.stat(path.join(REPO_ROOT, childRel));
        const { category, language } = classifyFile(childRel);
        acc.push({
          path: childRel,
          name: entry.name,
          dir: dirRel,
          ext: path.extname(entry.name).toLowerCase(),
          size: stat.size,
          category,
          language,
        });
      } catch {
        // Skip unreadable entries
      }
    }
  }
}

let cachedFiles: RepoFileEntry[] | null = null;

async function getRepoFiles(): Promise<RepoFileEntry[]> {
  if (cachedFiles) return cachedFiles;
  const files: RepoFileEntry[] = [];

  for (const rootFile of ALLOWED_ROOT_FILES) {
    try {
      const stat = await fs.stat(path.join(REPO_ROOT, rootFile));
      const { category, language } = classifyFile(rootFile);
      files.push({
        path: rootFile,
        name: rootFile,
        dir: '.',
        ext: path.extname(rootFile).toLowerCase(),
        size: stat.size,
        category,
        language,
      });
    } catch {
      // ignore
    }
  }

  for (const dir of ALLOWED_ROOT_DIRS) {
    await walkDir(dir, files);
  }

  files.sort((a, b) => a.path.localeCompare(b.path));
  cachedFiles = files;
  return files;
}

async function startServer() {
  const app = express();
  app.use(express.json({ limit: '1mb' }));

  // Serve authentic repo SVG logos from /docs
  app.use('/docs', express.static(path.join(REPO_ROOT, 'docs')));

  app.get('/api/health', (_req: Request, res: Response) => {
    res.json({ status: 'ok', runtime: `Node ${process.version}`, port: PORT });
  });

  app.get('/api/repo/summary', async (_req: Request, res: Response) => {
    try {
      const files = await getRepoFiles();
      const counts = {
        totalFiles: files.length,
        c89Sources: files.filter((f) => f.ext === '.c').length,
        cpp20Sources: files.filter((f) => f.ext === '.cc' || f.ext === '.hpp').length,
        headers: files.filter((f) => f.ext === '.h').length,
        shellScripts: files.filter((f) => f.ext === '.sh').length,
        docsAndSpecs: files.filter((f) => f.ext === '.md' || f.ext === '.txt').length,
        totalBytes: files.reduce((sum, f) => sum + f.size, 0),
      };

      const byCategory: Record<string, number> = {};
      for (const f of files) {
        byCategory[f.category] = (byCategory[f.category] || 0) + 1;
      }

      res.json({ counts, byCategory });
    } catch (err) {
      res.status(500).json({ error: 'Failed to inspect repository summary', detail: String(err) });
    }
  });

  app.get('/api/repo/files', async (req: Request, res: Response) => {
    try {
      const files = await getRepoFiles();
      const category = typeof req.query.category === 'string' ? req.query.category : '';
      const q = typeof req.query.q === 'string' ? req.query.q.trim().toLowerCase() : '';

      const filtered = files.filter((f) => {
        if (category && category !== 'all' && f.category !== category) return false;
        if (q && !f.path.toLowerCase().includes(q) && !f.language.toLowerCase().includes(q)) {
          return false;
        }
        return true;
      });

      res.json({ total: filtered.length, files: filtered });
    } catch (err) {
      res.status(500).json({ error: 'Failed to list repository files', detail: String(err) });
    }
  });

  app.get('/api/repo/file', async (req: Request, res: Response) => {
    const relPath = typeof req.query.path === 'string' ? req.query.path : '';
    const safeAbs = resolveSafeRepoPath(relPath);
    if (!safeAbs) {
      res.status(400).json({ error: 'Invalid or disallowed path' });
      return;
    }

    try {
      const stat = await fs.stat(safeAbs);
      if (!stat.isFile()) {
        res.status(400).json({ error: 'Requested path is not a file' });
        return;
      }
      const maxReadBytes = 256 * 1024;
      const buf = await fs.readFile(safeAbs);
      const truncated = buf.length > maxReadBytes;
      const content = buf.subarray(0, maxReadBytes).toString('utf8');
      const { category, language } = classifyFile(relPath);
      const sha256 = crypto.createHash('sha256').update(buf).digest('hex');

      res.json({
        path: relPath,
        size: stat.size,
        lines: content.split('\n').length,
        category,
        language,
        sha256,
        truncated,
        content,
      });
    } catch {
      res.status(404).json({ error: 'File not found' });
    }
  });

  app.get('/api/repo/search', async (req: Request, res: Response) => {
    const q = typeof req.query.q === 'string' ? req.query.q.trim() : '';
    const ignoreCase = req.query.i !== '0';
    if (!q || q.length < 2) {
      res.json({ query: q, matches: [], totalMatches: 0 });
      return;
    }

    try {
      const files = await getRepoFiles();
      const needle = ignoreCase ? q.toLowerCase() : q;
      const matches: Array<{ path: string; line: number; text: string }> = [];
      const maxMatches = 80;

      for (const f of files) {
        if (matches.length >= maxMatches) break;
        if (f.size > 300_000 || f.ext === '.svg') continue;

        const safeAbs = resolveSafeRepoPath(f.path);
        if (!safeAbs) continue;

        let text: string;
        try {
          text = await fs.readFile(safeAbs, 'utf8');
        } catch {
          continue;
        }

        const lines = text.split('\n');
        for (let idx = 0; idx < lines.length; idx++) {
          const rawLine = lines[idx];
          const haystack = ignoreCase ? rawLine.toLowerCase() : rawLine;
          if (haystack.includes(needle)) {
            matches.push({
              path: f.path,
              line: idx + 1,
              text: rawLine.trim().slice(0, 180),
            });
            if (matches.length >= maxMatches) break;
          }
        }
      }

      res.json({ query: q, matches, totalMatches: matches.length, capped: matches.length >= maxMatches });
    } catch (err) {
      res.status(500).json({ error: 'Search failed', detail: String(err) });
    }
  });

  app.post('/api/hash', async (req: Request, res: Response) => {
    const { text, filePath } = req.body as { text?: string; filePath?: string };

    try {
      let buffer: Buffer;
      let sourceLabel = 'stdin';

      if (typeof filePath === 'string' && filePath.trim().length > 0) {
        const safeAbs = resolveSafeRepoPath(filePath.trim());
        if (!safeAbs) {
          res.status(400).json({ error: 'Disallowed file path' });
          return;
        }
        buffer = await fs.readFile(safeAbs);
        sourceLabel = filePath.trim();
      } else {
        buffer = Buffer.from(typeof text === 'string' ? text : '', 'utf8');
      }

      res.json({
        source: sourceLabel,
        bytes: buffer.length,
        md5: crypto.createHash('md5').update(buffer).digest('hex'),
        sha256: crypto.createHash('sha256').update(buffer).digest('hex'),
        sha3_256: crypto.createHash('sha3-256').update(buffer).digest('hex'),
        sha512: crypto.createHash('sha512').update(buffer).digest('hex'),
      });
    } catch (err) {
      res.status(400).json({ error: 'Unable to hash input', detail: String(err) });
    }
  });

  if (process.env.NODE_ENV === 'production') {
    const distDir = path.join(REPO_ROOT, 'dist');
    app.use(express.static(distDir));
    app.get('*', (_req: Request, res: Response) => {
      res.sendFile(path.join(distDir, 'index.html'));
    });
  } else {
    const { createServer: createViteServer } = await import('vite');
    const vite = await createViteServer({
      server: { middlewareMode: true, hmr: false },
      appType: 'spa',
    });
    app.use(vite.middlewares);
  }

  app.listen(PORT, '0.0.0.0', () => {
    console.log(`Omnivault Workbench running on http://0.0.0.0:${PORT}`);
  });
}

startServer().catch((err) => {
  console.error('Failed to start Omnivault Workbench server:', err);
  process.exit(1);
});
