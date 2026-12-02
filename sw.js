const CACHE_NAME = 'pyrosentinel-v1';
const STATIC_ASSETS = [
  './',
  './index.html',
  './history.html',
  './manifest.json'
];

self.addEventListener('install', (event) => {
  event.waitUntil(
    caches.open(CACHE_NAME).then((cache) => cache.addAll(STATIC_ASSETS))
  );
  self.skipWaiting();
});

self.addEventListener('activate', (event) => {
  event.waitUntil(
    caches.keys().then((keys) =>
      Promise.all(
        keys
          .filter((key) => key !== CACHE_NAME)
          .map((key) => caches.delete(key))
      )
    )
  );
  self.clients.claim();
});

self.addEventListener('fetch', (event) => {
  const { request } = event;
  if (request.method !== 'GET') return;

  const url = new URL(request.url);

  // Ne pas intercepter les requêtes vers l'API FastAPI (port 8000) ni les hôtes externes
  if (url.origin !== self.location.origin) {
    return;
  }

  // Réseau d'abord pour les pages HTML afin de garder l'interface à jour, repli sur le cache si hors ligne
  if (request.mode === 'navigate' || url.pathname.endsWith('.html')) {
    event.respondWith(
      fetch(request)
        .then((response) => {
          const copy = response.clone();
          caches.open(CACHE_NAME).then((cache) => cache.put(request, copy));
          return response;
        })
        .catch(() => caches.match(request))
    );
    return;
  }

  // Cache d'abord pour les autres fichiers statiques locaux (ex. manifest, icônes)
  event.respondWith(
    caches.match(request).then((cached) => cached || fetch(request))
  );
});