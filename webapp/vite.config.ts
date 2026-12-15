/// <reference types="vitest/config" />
import { defineConfig, type Plugin } from 'vite';
import react from '@vitejs/plugin-react';
import { createHash } from 'node:crypto';
import { readdirSync, readFileSync } from 'node:fs';

const pkg = JSON.parse(readFileSync(new URL('./package.json', import.meta.url), 'utf8')) as { version: string };

/**
 * Emits sw.js with a precache list of every file of the build, so the app
 * shell works offline after the first visit. No third-party SW library.
 */
function serviceWorker(): Plugin {
  return {
    name: 'robot-tasks-sw',
    apply: 'build',
    generateBundle(_opts, bundle) {
      const files = Object.keys(bundle).filter((f) => !f.endsWith('.map') && !f.startsWith('flash/'));
      const publicFiles = ['manifest.webmanifest', 'icons/icon-192.png', 'icons/icon-512.png', 'icons/icon-maskable-512.png', 'icons/apple-touch-icon.png'];
      const precache = ['./', ...[...new Set([...files, ...publicFiles])].map((f) => `./${f}`)];
      const version = createHash('sha256').update(precache.join('\n')).update(pkg.version).digest('hex').slice(0, 12);
      const source = `// GENERATED at build time (vite.config.ts). Offline app shell for Robot Tasks.
const CACHE = 'robot-tasks-${version}';
const PRECACHE = ${JSON.stringify(precache)};

self.addEventListener('install', (event) => {
  event.waitUntil(caches.open(CACHE).then((c) => c.addAll(PRECACHE)).then(() => self.skipWaiting()));
});

self.addEventListener('activate', (event) => {
  event.waitUntil(
    caches.keys().then((keys) => Promise.all(keys.filter((k) => k.startsWith('robot-tasks-') && k !== CACHE).map((k) => caches.delete(k))))
      .then(() => self.clients.claim()),
  );
});

self.addEventListener('fetch', (event) => {
  const req = event.request;
  const url = new URL(req.url);
  if (req.method !== 'GET' || url.origin !== self.location.origin) return;
  // Firmware update and setup pages: always straight from the network
  // (the setup page receives the Spotify login redirect).
  if (url.pathname.includes('/flash/') || url.pathname.includes('/setup/')) return;
  if (req.mode === 'navigate') {
    // Network first (fresh version when online), cached shell when offline.
    event.respondWith(
      Promise.race([fetch(req), new Promise((_, reject) => setTimeout(() => reject(new Error('slow')), 3000))])
        .then((res) => {
          if (res && res.ok) caches.open(CACHE).then((c) => c.put('./', res.clone()));
          return res;
        })
        .catch(() => caches.match('./', { ignoreSearch: true }).then((r) => r || caches.match('./index.html'))),
    );
    return;
  }
  // Hashed assets never change: cache first.
  event.respondWith(caches.match(req, { ignoreSearch: true }).then((hit) => hit || fetch(req)));
});
`;
      this.emitFile({ type: 'asset', fileName: 'sw.js', source });
    },
  };
}

/**
 * The firmware update page (public/flash/index.html) uses ESP Web Tools
 * (Apache-2.0). Its prebuilt browser bundle is copied from node_modules into
 * flash/ewt/ at build time: no CDN, and not part of the app's offline cache.
 */
function espWebTools(): Plugin {
  return {
    name: 'robot-eyes-esp-web-tools',
    apply: 'build',
    generateBundle() {
      const dir = new URL('./node_modules/esp-web-tools/dist/web/', import.meta.url);
      for (const f of readdirSync(dir)) {
        if (!f.endsWith('.js')) continue;
        this.emitFile({ type: 'asset', fileName: `flash/ewt/${f}`, source: readFileSync(new URL(f, dir)) });
      }
    },
  };
}

export default defineConfig({
  // Relative base: the same build works on GitHub Pages (/<repo>/), Cloudflare Pages (/) and any sub-path.
  base: './',
  plugins: [react(), serviceWorker(), espWebTools()],
  define: { __APP_VERSION__: JSON.stringify(pkg.version) },
  build: { target: 'es2020', sourcemap: false },
  server: { host: '127.0.0.1', port: 5173 },
  preview: { host: '127.0.0.1', port: 4173 },
  test: {
    environment: 'jsdom',
    setupFiles: ['./test/setup.ts'],
    include: ['test/**/*.test.{ts,tsx}'],
    testTimeout: 30_000,
    hookTimeout: 30_000,
  },
});
