import express from 'express';
import fs from 'fs';
import os from 'os';
import path from 'path';
import { execFile } from 'child_process';
import { createServer as createViteServer } from 'vite';

const ROOT_DIR = path.resolve(process.cwd());
const ALLOWED_ROOTS = ['docs', 'termux-waycomp', 'android'];

interface RepoNode {
  name: string;
  path: string;
  kind: 'file' | 'dir';
  sizeBytes?: number;
  children?: RepoNode[];
}

function resolveAllowedPath(relPath: string): { normalized: string; absPath: string } | null {
  if (!relPath || relPath.includes('\0')) return null;
  const normalized = path.posix.normalize(relPath).replace(/^\/+/, '');
  const top = normalized.split('/')[0];
  if (!ALLOWED_ROOTS.includes(top)) return null;
  const abs = path.resolve(ROOT_DIR, normalized);
  const rootPrefix = path.resolve(ROOT_DIR, top);
  if (abs !== rootPrefix && !abs.startsWith(rootPrefix + path.sep)) {
    return null;
  }
  if (!fs.existsSync(abs)) return null;
  const realAbs = fs.realpathSync(abs);
  const realRoot = fs.realpathSync(rootPrefix);
  if (realAbs !== realRoot && !realAbs.startsWith(realRoot + path.sep)) {
    return null;
  }
  return { normalized, absPath: realAbs };
}

function buildTree(relDir: string): RepoNode[] {
  const absDir = path.resolve(ROOT_DIR, relDir);
  if (!fs.existsSync(absDir)) return [];
  const entries = fs.readdirSync(absDir, { withFileTypes: true });
  entries.sort((a, b) => {
    if (a.isDirectory() !== b.isDirectory()) return a.isDirectory() ? -1 : 1;
    return a.name.localeCompare(b.name);
  });

  const nodes: RepoNode[] = [];
  for (const entry of entries) {
    if (entry.name.startsWith('.') || entry.name === 'build') continue;
    const childRel = path.posix.join(relDir, entry.name);
    if (entry.isDirectory()) {
      nodes.push({
        name: entry.name,
        path: childRel,
        kind: 'dir',
        children: buildTree(childRel),
      });
    } else if (entry.isFile()) {
      const stat = fs.statSync(path.resolve(ROOT_DIR, childRel));
      nodes.push({
        name: entry.name,
        path: childRel,
        kind: 'file',
        sizeBytes: stat.size,
      });
    }
  }
  return nodes;
}

async function startServer() {
  const app = express();
  const PORT = 3000;

  app.get('/api/repo/tree', (_req, res) => {
    const tree: RepoNode[] = ALLOWED_ROOTS.map((root) => ({
      name: root,
      path: root,
      kind: 'dir' as const,
      children: buildTree(root),
    }));
    res.json({ tree });
  });

  app.get('/api/repo/file', (req, res) => {
    const rawPath = typeof req.query.path === 'string' ? req.query.path : '';
    const resolved = resolveAllowedPath(rawPath);
    if (!resolved) {
      res.status(400).json({ error: 'Invalid, disallowed, or missing file path.' });
      return;
    }
    if (!fs.statSync(resolved.absPath).isFile()) {
      res.status(404).json({ error: 'File not found.' });
      return;
    }
    const content = fs.readFileSync(resolved.absPath, 'utf-8');
    res.json({ path: resolved.normalized, content });
  });

  app.get('/api/host-probe', (_req, res) => {
    const kgsl = fs.existsSync('/dev/kgsl-3d0');
    const renderNode = fs.existsSync('/dev/dri/renderD128');
    const ashmem = fs.existsSync('/dev/ashmem');
    const ctlBin = '/tmp/wc-build/termux-waycomp';

    const kernelRelease = os.release();

    if (fs.existsSync(ctlBin)) {
      execFile(ctlBin, ['doctor'], { timeout: 2000 }, (err, stdout, stderr) => {
        res.json({
          platform: process.platform,
          arch: process.arch,
          kernelRelease,
          kgslAccessible: kgsl,
          renderNodeAccessible: renderNode,
          ashmemAccessible: ashmem,
          doctorExitCode: err && typeof err.code === 'number' ? err.code : 0,
          doctorOutput: (stdout + '\n' + stderr).trim(),
        });
      });
      return;
    }

    res.json({
      platform: process.platform,
      arch: process.arch,
      kernelRelease,
      kgslAccessible: kgsl,
      renderNodeAccessible: renderNode,
      ashmemAccessible: ashmem,
      doctorExitCode: null,
      doctorOutput: 'Native C11 doctor binary not built in /tmp/wc-build.',
    });
  });

  const isProd = process.env.NODE_ENV === 'production';
  if (!isProd) {
    const vite = await createViteServer({
      server: { middlewareMode: true },
      appType: 'spa',
    });
    app.use(vite.middlewares);
  } else {
    const distDir = path.resolve(ROOT_DIR, 'dist');
    app.use(express.static(distDir));
    app.get('*', (_req, res) => {
      res.sendFile(path.join(distDir, 'index.html'));
    });
  }

  app.listen(PORT, '0.0.0.0', () => {
    console.log(`termux-waycomp workbench listening on http://0.0.0.0:${PORT}`);
  });
}

startServer();
