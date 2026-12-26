// Rien n'est gardé en cache : la page vient toujours de la régie. Ce fichier sert seulement à l'installation
// et à expliquer pourquoi la page ne s'ouvre pas quand le PC est injoignable.
self.addEventListener("install", () => self.skipWaiting());
self.addEventListener("activate", (e) => e.waitUntil(self.clients.claim()));
const PANNE = `<!doctype html><html lang="fr"><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Écran de la télé</title>
<style>body{margin:0;min-height:100vh;display:grid;place-content:center;gap:12px;padding:24px;box-sizing:border-box;text-align:center;background:#101418;color:#e6e9ed;font:16px/1.5 "Segoe UI",Roboto,system-ui,sans-serif}h1{font-size:20px;margin:0}p{margin:0;max-width:36ch;color:#b8bfc7}a{justify-self:center;background:#ffb454;color:#2c1600;padding:12px 24px;border-radius:12px;text-decoration:none;font-weight:600}</style>
<h1>Le PC ne répond pas</h1><p>Vérifie que Tailscale est connecté sur cet appareil et que le PC est allumé.</p><a href="/">Réessayer</a></html>`;
self.addEventListener("fetch", (e) => {
  if (e.request.mode !== "navigate") return;
  e.respondWith(fetch(e.request).then((r) => (r.status === 502 ? Promise.reject() : r)).catch(() => new Response(PANNE, { status: 503, headers: { "content-type": "text/html; charset=utf-8" } })));
});
