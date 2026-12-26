import { createHash } from "node:crypto";
import { createServer, type Server } from "node:http";
import { readFile } from "node:fs/promises";
import { WebSocketServer, type WebSocket } from "ws";
import { hoteAdmis, origineAdmise } from "../commun/actions.ts";
import type { Regie } from "./regie.ts";

/** Liste fermée : aucun chemin venu du navigateur ne touche le disque. */
const FICHIERS: Record<string, [string, string]> = {
  "/": ["public/index.html", "text/html"],
  "/style.css": ["public/style.css", "text/css"],
  "/icone.svg": ["public/icone.svg", "image/svg+xml"],
  "/manifeste.webmanifest": ["public/manifeste.webmanifest", "application/manifest+json"],
  "/service.js": ["public/service.js", "text/javascript"],
  "/icone-192.png": ["public/icone-192.png", "image/png"],
  "/icone-512.png": ["public/icone-512.png", "image/png"],
  "/icone-pleine-512.png": ["public/icone-pleine-512.png", "image/png"],
  "/page/page.js": ["dist/page/page.js", "text/javascript"],
  "/page/lecteur.js": ["dist/page/lecteur.js", "text/javascript"],
  "/commun/actions.js": ["dist/commun/actions.js", "text/javascript"],
  "/commun/applis.js": ["dist/commun/applis.js", "text/javascript"],
  "/commun/noir.js": ["dist/commun/noir.js", "text/javascript"],
  "/commun/trame.js": ["dist/commun/trame.js", "text/javascript"],
  "/commun/synchro.js": ["dist/commun/synchro.js", "text/javascript"],
};
const RACINE = new URL("../../", import.meta.url);
/** Empreinte de tout ce qui est servi. Une page installée peut rester ouverte des jours : elle se recharge si l'empreinte change. */
async function empreinte(): Promise<string> {
  const h = createHash("sha256");
  for (const [fichier] of Object.values(FICHIERS)) h.update(await readFile(new URL(fichier, RACINE)).catch(() => ""));
  return h.digest("hex").slice(0, 16);
}

export function serveurWeb(regie: Regie, origines: () => readonly string[]): Server {
  const version = empreinte();
  const http = createServer((req, res) => {
    const refuser = (code: number) => { res.writeHead(code, { "content-type": "text/plain; charset=utf-8" }).end(code === 404 ? "Introuvable" : "Refusé"); };
    if (!hoteAdmis(req.headers.host, origines())) return refuser(403);
    if (req.method !== "GET" && req.method !== "HEAD") return refuser(405);
    const chemin = (req.url ?? "/").split("?")[0]!;
    if (!Object.hasOwn(FICHIERS, chemin)) return refuser(404);
    const [fichier, type] = FICHIERS[chemin]!;
    readFile(new URL(fichier, RACINE)).then((corps) => {
      res.writeHead(200, {
        "content-type": type.startsWith("image/png") ? type : `${type}; charset=utf-8`, "cache-control": "no-store", "x-content-type-options": "nosniff", "referrer-policy": "no-referrer",
        "content-security-policy": "default-src 'none'; script-src 'self'; style-src 'self'; img-src 'self'; connect-src 'self'; manifest-src 'self'; worker-src 'self'; frame-ancestors 'none'; base-uri 'none'; form-action 'none'",
      }).end(req.method === "HEAD" ? undefined : corps);
    }, () => refuser(404));
  });
  const wss = new WebSocketServer({ noServer: true, maxPayload: 4096, perMessageDeflate: false });
  http.on("upgrade", (req, socket, tete) => {
    socket.on("error", () => {});
    if (req.url !== "/direct" || !origineAdmise(req.headers.origin, req.headers.host, origines())) {
      socket.end("HTTP/1.1 403 Forbidden\r\nConnection: close\r\nContent-Length: 0\r\n\r\n");
      return;
    }
    wss.handleUpgrade(req, socket, tete, (ws) => brancher(regie, ws));
  });
  // Un téléphone qui disparaît sans prévenir ne doit pas garder la capture ouverte.
  const vivants = new WeakSet<WebSocket>();
  const ronde = setInterval(() => {
    for (const ws of wss.clients) { if (!vivants.has(ws)) { ws.terminate(); continue; } vivants.delete(ws); ws.ping(); }
  }, 10_000);
  ronde.unref();
  http.on("close", () => clearInterval(ronde));
  function brancher(r: Regie, ws: WebSocket) {
    vivants.add(ws);
    ws.on("pong", () => vivants.add(ws));
    const send = (d: string | Uint8Array) => { if (ws.readyState === ws.OPEN) ws.send(d); };
    void version.then((v) => send(JSON.stringify({ t: "version", version: v })));
    const s = r.ajouter({ send, close: () => ws.terminate() });
    ws.on("message", (d, binaire) => { vivants.add(ws); if (!binaire) r.message(s, d.toString()); });
    ws.on("error", () => {});
    ws.on("close", () => r.retirer(s));
  }
  return http;
}
