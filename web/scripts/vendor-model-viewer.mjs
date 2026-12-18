// Copies the pinned <model-viewer> build (three.js included) into the docs so
// the drive box's 3D viewer on the Build & order page is served by the site
// itself, like mermaid and Scalar (SQMeter spec 024 FR-004: no CDN).
// The copy is generated and git-ignored; CI runs this before `mkdocs build`.
import { copyFileSync, mkdirSync, readFileSync } from 'node:fs';
import { dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';

// The package's exports don't include package.json, so read it by path.
const web = join(dirname(fileURLToPath(import.meta.url)), '..');
const pkgDir = join(web, 'node_modules', '@google', 'model-viewer');
const { version } = JSON.parse(readFileSync(join(pkgDir, 'package.json'), 'utf8'));
const source = join(pkgDir, 'dist', 'model-viewer.min.js');
const target = join(web, '..', 'docs', 'assets', 'javascripts', 'vendor', 'model-viewer.min.js');

mkdirSync(dirname(target), { recursive: true });
copyFileSync(source, target);
console.log(`@google/model-viewer ${version} -> ${target}`);
