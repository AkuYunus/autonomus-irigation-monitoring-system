// Service worker Smart Irrigation.
// Data kelembapan/pompa datang lewat MQTT (WebSocket) sehingga tidak pernah
// di-cache. Yang di-cache hanya aset statis agar aplikasi cepat terbuka dan
// tetap menampilkan kerangka halaman saat HP tidak punya internet.
const VERSION = "v1";
const STATIC_CACHE = `si-static-${VERSION}`;
const PAGE_CACHE = `si-pages-${VERSION}`;

self.addEventListener("install", () => self.skipWaiting());

self.addEventListener("activate", (event) => {
  event.waitUntil(
    caches.keys()
      .then((keys) => Promise.all(keys.filter((k) => ![STATIC_CACHE, PAGE_CACHE].includes(k)).map((k) => caches.delete(k))))
      .then(() => self.clients.claim())
  );
});

self.addEventListener("fetch", (event) => {
  const req = event.request;
  if (req.method !== "GET") return;
  const url = new URL(req.url);
  if (url.origin !== self.location.origin) return;

  // Aset build Next.js (nama berhash, aman di-cache lama) dan ikon.
  if (url.pathname.startsWith("/_next/static/") || url.pathname.startsWith("/icons/")) {
    event.respondWith(
      caches.open(STATIC_CACHE).then(async (cache) => {
        const hit = await cache.match(req);
        if (hit) return hit;
        const res = await fetch(req);
        if (res.ok) cache.put(req, res.clone());
        return res;
      })
    );
    return;
  }

  // Halaman: utamakan jaringan, cadangkan salinan terakhir saat offline.
  if (req.mode === "navigate") {
    event.respondWith(
      fetch(req)
        .then((res) => {
          if (res.ok) caches.open(PAGE_CACHE).then((c) => c.put(req, res.clone()));
          return res;
        })
        .catch(async () => (await caches.match(req)) || (await caches.match("/")) || Response.error())
    );
  }
});
