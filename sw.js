const CACHE_NAME = 'pyrosentinel-v3';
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

  if (url.origin !== self.location.origin) {
    return;
  }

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

  event.respondWith(
    caches.match(request).then((cached) => cached || fetch(request))
  );
});

self.addEventListener('push', (event) => {
  let payload = {
    title: '🚨 Alerte ROUGE • PyroSentinel',
    body: 'Une balise signale une alerte critique.',
    unitId: ''
  };

  if (event.data) {
    try {
      const parsed = event.data.json();
      payload = { ...payload, ...parsed };
    } catch {
      payload.body = event.data.text();
    }
  }

  event.waitUntil(
    self.registration.showNotification(payload.title, {
      body: payload.body,
      icon: './icons/icon-192.png',
      badge: './icons/icon-192.png',
      tag: payload.unitId ? `pyrosentinel-red-${payload.unitId}` : 'pyrosentinel-red',
      renotify: true,
      requireInteraction: true,
      vibrate: [300, 150, 300],
      data: {
        unitId: payload.unitId,
        url: payload.unitId ? `./index.html?unit_id=${encodeURIComponent(payload.unitId)}` : './index.html'
      },
      actions: [
        { action: 'open-map', title: '📍 Voir sur la carte' },
        { action: 'dismiss', title: 'Ignorer' }
      ]
    })
  );
});

self.addEventListener('notificationclick', (event) => {
  event.notification.close();

  if (event.action === 'dismiss') {
    return;
  }

  const unitId = (event.notification.data && event.notification.data.unitId) || '';
  const targetUrl =
    (event.notification.data && event.notification.data.url) ||
    (unitId ? `./index.html?unit_id=${encodeURIComponent(unitId)}` : './index.html');

  event.waitUntil(
    clients.matchAll({ type: 'window', includeUncontrolled: true }).then((clientList) => {
      for (const client of clientList) {
        if (client.url.includes('index.html') && 'focus' in client) {
          if (unitId) {
            client.postMessage({ type: 'FOCUS_UNIT', unitId });
          }
          return client.focus();
        }
      }
      if (clients.openWindow) {
        return clients.openWindow(targetUrl);
      }
    })
  );
});