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
  "/page/page.js": ["dist/page/page.js", "text/javascript"],
  "/page/lecteur.js": ["dist/page/lecteur.js", "text/javascript"],
  "/commun/actions.js": ["dist/commun/actions.js", "text/javascript"],
  "/commun/trame.js": ["dist/commun/trame.js", "text/javascript"],
  "/commun/synchro.js": ["dist/commun/synchro.js", "text/javascript"],
};
const RACINE = new URL("../../", import.meta.url);

export function serveurWeb(regie: Regie, origines: () => readonly string[]): Server {
  const http = createServer((req, res) => {
    const refuser = (code: number) => { res.writeHead(code, { "content-type": "text/plain; charset=utf-8" }).end(code === 404 ? "Introuvable" : "Refusé"); };
    if (!hoteAdmis(req.headers.host, origines())) return refuser(403);
    if (req.method !== "GET" && req.method !== "HEAD") return refuser(405);
    const chemin = (req.url ?? "/").split("?")[0]!;
    if (!Object.hasOwn(FICHIERS, chemin)) return refuser(404);
    const [fichier, type] = FICHIERS[chemin]!;
    readFile(new URL(fichier, RACINE)).then((corps) => {
      res.writeHead(200, {
        "content-type": `${type}; charset=utf-8`, "cache-control": "no-cache", "x-content-type-options": "nosniff", "referrer-policy": "no-referrer",
        "content-security-policy": "default-src 'none'; script-src 'self'; style-src 'self'; img-src 'self'; connect-src 'self'; frame-ancestors 'none'; base-uri 'none'; form-action 'none'",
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
    const s = r.ajouter({ send: (d) => { if (ws.readyState === ws.OPEN) ws.send(d); }, close: () => ws.terminate() });
    ws.on("message", (d, binaire) => { vivants.add(ws); if (!binaire) r.message(s, d.toString()); });
    ws.on("error", () => {});
    ws.on("close", () => r.retirer(s));
  }
  return http;
}
