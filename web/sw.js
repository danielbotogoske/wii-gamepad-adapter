/* SPDX-License-Identifier: MIT */
/* Lets the panel open without internet. Online, the newest page always wins. */
const CACHE = `wii-adapter-panel:${registration.scope}`; // Other pages of the same site have caches too.
const FILES = ['./', 'manifest.webmanifest', 'icon-192.png', 'icon-512.png'];
const NETWORK_TIMEOUT_MS = 4000;

self.addEventListener('install', (event) => {
  self.skipWaiting();
  event.waitUntil(caches.open(CACHE).then((cache) => cache.addAll(FILES)));
});

self.addEventListener('activate', (event) => event.waitUntil(self.clients.claim()));

async function fetchAndStore(request) {
  const response = await fetch(request, { cache: 'no-cache' });
  if (response.ok) {
    const cache = await caches.open(CACHE);
    await cache.put(request, response.clone());
  }
  return response;
}

async function respond(request) {
  const cache = await caches.open(CACHE);
  const stored = await cache.match(request, { ignoreSearch: true });
  const fresh = fetchAndStore(request);
  if (!stored) return fresh;
  const timeout = new Promise((resolve) => { setTimeout(resolve, NETWORK_TIMEOUT_MS, stored); });
  return Promise.race([fresh.catch(() => stored), timeout]);
}

self.addEventListener('fetch', (event) => {
  const { request } = event;
  const isOwnFile = FILES.some((file) => new URL(file, registration.scope).pathname === new URL(request.url).pathname);
  if (request.method === 'GET' && isOwnFile) event.respondWith(respond(request));
});
