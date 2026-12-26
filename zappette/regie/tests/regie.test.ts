import { test, type TestContext } from "node:test";
import assert from "node:assert/strict";
import { once } from "node:events";
import type { AddressInfo } from "node:net";
import { setTimeout as attendre } from "node:timers/promises";
import WebSocket from "ws";
import { Regie, type Capture, type Options, type Paquet, type SourceImage } from "../src/serveur/regie.ts";
import type { Media } from "../src/commun/applis.ts";
import { serveurWeb } from "../src/serveur/web.ts";
import { Genre, ecrireTrame, lireTrame } from "../src/commun/trame.ts";

/** Les minuteries de Windows ont un pas de 15 ms : on attend le résultat, pas une durée. */
async function jusqua(vrai: () => boolean) { for (let i = 0; i < 200 && !vrai(); i++) await attendre(5); assert.ok(vrai()); }

function banc(t: TestContext, { echecs = 0, lent = 1, pc = false } = {}) {
  const j = { ouvertures: [] as Options[], fermetures: 0, touches: [] as string[], textes: [] as string[], cles: 0, enMeme: 0, maxEnMeme: 0, heure: 10_000, eveillee: true, appli: "com.google.android.tvlauncher", media: null as Media | null, panne: false, releves: 0, sansCapture: [] as string[], sources: [] as string[], recevoir: (_: Paquet) => {}, tomber: (_: string) => {} };
  const source = (nom: string): SourceImage => ({
    ouvrir: async (o, recevoir) => {
      j.sources.push(nom); j.ouvertures.push(o); await attendre(lent);
      if (echecs-- > 0) throw new Error("La télé ne répond pas.");
      j.recevoir = recevoir; j.maxEnMeme = Math.max(j.maxEnMeme, ++j.enMeme);
      let ferme = false;
      const c: Capture = {
        fin: new Promise((r) => { j.tomber = (x) => { if (!ferme) { ferme = true; j.enMeme--; } r(x); }; }),
        touche: async (x) => { j.touches.push(x); }, texte: async (x) => { j.textes.push(x); return []; }, imageCle: async () => { j.cles++; },
        fermer: async () => { if (!ferme) { ferme = true; j.enMeme--; } j.fermetures++; await attendre(1); },
      };
      return c;
    },
  });
  const regie = new Regie({
    ecran: source("tele"), ...(pc ? { pc: source("pc") } : {}),
    releve: async () => { j.releves++; if (j.panne) throw new Error("Impossible de savoir."); return { eveillee: j.eveillee, appli: j.appli }; },
    media: async () => j.media,
    touche: async (x) => { j.sansCapture.push(x); },
  }, { souffle: 60, rythme: 10, delais: [5], maintenant: () => j.heure });
  t.after(() => regie.fermer());
  const page = () => {
    const recus: (string | Uint8Array)[] = [];
    const s = regie.ajouter({ send: (d) => recus.push(d), close() {} });
    return { s, recus, images: () => recus.filter((r): r is Uint8Array => typeof r !== "string").map((r) => lireTrame(r.slice().buffer)), dit: (o: unknown) => regie.message(s, JSON.stringify(o)) };
  };
  const envoi = (genre: Genre, pts = 1) => j.recevoir({ genre, pts, data: new Uint8Array([pts & 255]) });
  const etats = (p: { recus: (string | Uint8Array)[] }, t: string) => p.recus.filter((x) => typeof x === "string").map((x) => JSON.parse(x as string)).filter((e) => e.t === t);
  return { j, regie, page, envoi, etats };
}
test("trame : aller et retour, y compris un horodatage de 15 jours", () => {
  const t = { genre: Genre.image, seq: 4_000_000_000, pts: 1_318_191_578_123, data: new Uint8Array([1, 2, 3]) };
  assert.deepEqual(lireTrame(ecrireTrame(t).buffer), t);
});
test("démarre à la première page, s'arrête après la dernière, une seule capture à la fois", async (t) => {
  const { j, regie, page } = banc(t);
  await attendre(5); assert.equal(j.ouvertures.length, 0);
  const a = page(), b = page(); await attendre(10);
  assert.equal(j.ouvertures.length, 1);
  regie.retirer(a.s); await attendre(120); assert.equal(regie.captureActive, true);
  regie.retirer(b.s); await attendre(5); assert.equal(regie.captureActive, true);
  await attendre(120); assert.equal(regie.captureActive, false); assert.equal(j.fermetures, 1); assert.equal(j.maxEnMeme, 1);
});
test("recharger la page ne relance pas la capture", async (t) => {
  const { j, regie, page } = banc(t);
  const a = page(); await jusqua(() => regie.captureActive); regie.retirer(a.s); await attendre(5); page(); await attendre(120);
  assert.equal(j.ouvertures.length, 1); assert.equal(j.fermetures, 0);
});
test("page masquée sans son : la capture s'arrête ; avec le son elle continue", async (t) => {
  const { j, regie, page } = banc(t);
  const a = page(); await attendre(10); a.dit({ t: "visible", actif: false }); await attendre(120); assert.equal(regie.captureActive, false);
  a.dit({ t: "visible", actif: true }); a.dit({ t: "son", actif: true }); await attendre(20);
  a.dit({ t: "visible", actif: false }); await attendre(120); assert.equal(regie.captureActive, true);
  assert.equal(j.ouvertures.at(-1)!.son, true);
});
test("son et netteté relancent la capture sans chevauchement", async (t) => {
  const { j, page } = banc(t);
  const a = page(); await attendre(10); a.dit({ t: "son", actif: true }); a.dit({ t: "qualite", qualite: "net" }); await attendre(30);
  assert.deepEqual(j.ouvertures.at(-1), { qualite: "net", son: true }); assert.equal(j.maxEnMeme, 1);
});
test("réessaie après un échec et après une coupure", async (t) => {
  const { j, regie, page } = banc(t, { echecs: 2 });
  const a = page(); await jusqua(() => regie.captureActive); assert.equal(j.ouvertures.length, 3);
  assert.ok(a.recus.some((r) => typeof r === "string" && r.includes("ne répond pas")));
  j.tomber("wifi"); await jusqua(() => j.ouvertures.length === 4 && regie.captureActive);
});
test("une page commence toujours par la configuration et une image clé", async (t) => {
  const { page, envoi } = banc(t);
  const a = page(); await attendre(10);
  envoi(Genre.configVideo, 9); envoi(Genre.image); envoi(Genre.imageCle, 2); envoi(Genre.image, 3);
  assert.deepEqual(a.images().map((i) => i.genre), [Genre.configVideo, Genre.imageCle, Genre.image]);
});
test("réseau lent : la file ne grossit pas, on saute au direct, les autres pages ne souffrent pas", async (t) => {
  const { j, page, envoi } = banc(t);
  const lent = page(), bon = page(); await attendre(10);
  envoi(Genre.configVideo); envoi(Genre.imageCle);
  for (let i = 0; i < 300; i++) { j.heure += 16; envoi(Genre.image, i); bon.dit({ t: "vu", seq: bon.images().at(-1)!.seq }); }
  assert.ok(lent.images().length < 50, `${lent.images().length} images en file`); assert.equal(bon.images().length, 302);
  const avant = lent.images().length;
  lent.dit({ t: "vu", seq: lent.images().at(-1)!.seq });
  j.heure += 1100; const cles = j.cles; envoi(Genre.image); assert.equal(j.cles, cles + 1);
  envoi(Genre.imageCle, 77);
  assert.deepEqual(lent.images().slice(avant).map((i) => i.genre), [Genre.configVideo, Genre.imageCle]);
});
test("le son ne va qu'à ceux qui l'ont demandé", async (t) => {
  const { page, envoi } = banc(t);
  const a = page(), b = page(); a.dit({ t: "son", actif: true }); await attendre(20); envoi(Genre.son);
  assert.equal(a.images().length, 1); assert.equal(b.images().length, 0);
});
test("les touches passent, le reste non", async (t) => {
  const { j, page } = banc(t);
  const a = page(); await attendre(10);
  assert.equal(a.dit({ t: "touche", touche: "ok" }), true); assert.equal(a.dit({ t: "shell", commande: "reboot" }), false); assert.equal(a.dit({ t: "texte", texte: "été" }), true);
  assert.deepEqual(j.touches, ["ok"]); assert.deepEqual(j.textes, ["été"]);
});
const RECEPTEUR = "fr.telesansfil.recepteur";
for (const appli of [RECEPTEUR, `${RECEPTEUR}.rapide`]) {
  test(`${appli} déjà devant : aucune capture, quoi que demande la page`, async (t) => {
    const { j, page, etats } = banc(t); j.appli = appli;
    const a = page(); a.dit({ t: "son", actif: true }); a.dit({ t: "qualite", qualite: "net" }); a.dit({ t: "cle" }); a.dit({ t: "visible", actif: false }); a.dit({ t: "visible", actif: true });
    await jusqua(() => etats(a, "etat").at(-1).etat === "pc"); await attendre(100);
    assert.equal(j.ouvertures.length, 0);
  });
  test(`${appli} passe devant : la capture s'arrête, plus aucune image, puis reprend`, async (t) => {
    const { j, regie, page, envoi, etats } = banc(t);
    const a = page(); await jusqua(() => regie.captureActive);
    j.appli = appli; await jusqua(() => !regie.captureActive && etats(a, "etat").at(-1).etat === "pc");
    const n = a.images().length; envoi(Genre.imageCle); assert.equal(a.images().length, n);
    await attendre(60); assert.equal(j.ouvertures.length, 1);
    j.appli = "com.netflix.ninja"; await jusqua(() => regie.captureActive); assert.equal(j.ouvertures.length, 2); assert.equal(j.maxEnMeme, 1);
  });
}
test("récepteur devant pendant l'ouverture : la capture est refermée sans avoir montré d'image", async (t) => {
  const { j, regie, page, envoi } = banc(t, { lent: 60 });
  const a = page(); await jusqua(() => j.ouvertures.length === 1); j.appli = RECEPTEUR;
  await jusqua(() => j.fermetures === 1); envoi(Genre.imageCle);
  assert.equal(a.images().length, 0); assert.equal(regie.captureActive, false);
});
test("récepteur devant juste après le départ de la page : pas de délai de grâce", async (t) => {
  const { j, regie, page } = banc(t);
  const a = page(); await jusqua(() => regie.captureActive); regie.retirer(a.s); j.appli = RECEPTEUR;
  await attendre(40); assert.equal(regie.captureActive, false);
});
test("appli inconnue ou lecture en panne : on ne capture pas, on réessaie", async (t) => {
  const { j, regie, page, etats } = banc(t); j.panne = true;
  const a = page(); await jusqua(() => etats(a, "etat").some((e) => e.etat === "erreur")); assert.equal(j.ouvertures.length, 0);
  j.panne = false; await jusqua(() => regie.captureActive);
  j.panne = true; await jusqua(() => !regie.captureActive); await attendre(50); assert.equal(j.ouvertures.length, 1);
});
test("volume et muet bloqués seulement en mode rapide ; les autres touches passent sans capture", async (t) => {
  const { j, page, etats } = banc(t); j.appli = `${RECEPTEUR}.rapide`;
  const a = page(); await jusqua(() => etats(a, "salon").at(-1).salon?.volumeBloque === true);
  for (const touche of ["volumePlus", "volumeMoins", "muet"]) assert.equal(a.dit({ t: "touche", touche }), false);
  assert.equal(a.dit({ t: "touche", touche: "accueil" }), true); assert.equal(a.dit({ t: "texte", texte: "a" }), false);
  j.appli = RECEPTEUR; await jusqua(() => etats(a, "salon").at(-1).salon.volumeBloque === false);
  assert.equal(a.dit({ t: "touche", touche: "volumePlus" }), true); assert.deepEqual(j.sansCapture, ["accueil", "volumePlus"]);
});
test("veille : pas de capture, Marche passe, l'image vient au réveil", async (t) => {
  const { j, regie, page, etats } = banc(t); j.eveillee = false;
  const a = page(); await jusqua(() => etats(a, "etat").at(-1).etat === "veille"); assert.equal(j.ouvertures.length, 0);
  a.dit({ t: "touche", touche: "marche" }); assert.deepEqual(j.sansCapture, ["marche"]);
  j.eveillee = true; await jusqua(() => regie.captureActive);
});
test("la télé n'est plus interrogée quand personne ne regarde", async (t) => {
  const { j, regie, page } = banc(t);
  const a = page(); await jusqua(() => regie.captureActive); regie.retirer(a.s); await attendre(150);
  const n = j.releves; await attendre(80); assert.equal(j.releves, n);
});
test("la session média arrive à la page, sans répéter une position qui avance normalement", async (t) => {
  const { j, page, etats } = banc(t); j.appli = "com.netflix.ninja"; j.media = { titre: "Le film", sousTitre: null, etat: "pause", position: 60, vitesse: 0 };
  const a = page(); await jusqua(() => etats(a, "salon").at(-1).salon?.media?.titre === "Le film");
  const n = etats(a, "salon").length; await attendre(150); assert.equal(etats(a, "salon").length, n);
  j.media = { ...j.media, position: 90 }; await jusqua(() => etats(a, "salon").at(-1).salon.media.position === 90);
});
test("une source d'image du PC prendrait la place de la capture", async (t) => {
  const { j, regie, page } = banc(t, { pc: true });
  page(); await jusqua(() => regie.captureActive); j.appli = RECEPTEUR;
  await jusqua(() => j.sources.length === 2 && regie.captureActive); assert.deepEqual(j.sources, ["tele", "pc"]); assert.equal(j.maxEnMeme, 1);
});
test("HTTP et WebSocket : Host, Origin, chemins", async (t) => {
  const { regie, page: _ } = banc(t);
  let port = 0;
  const http = serveurWeb(regie, () => [`http://127.0.0.1:${port}`]);
  http.listen(0, "127.0.0.1"); await once(http, "listening"); port = (http.address() as AddressInfo).port;
  t.after(() => { http.close(); http.closeAllConnections(); });
  const u = `http://127.0.0.1:${port}`;
  assert.equal((await fetch(u)).status, 200);
  for (const c of ["/manifeste.webmanifest", "/service.js", "/icone-192.png", "/icone-512.png", "/icone-pleine-512.png", "/commun/applis.js", "/commun/noir.js"]) assert.equal((await fetch(u + c)).status, 200, c);
  assert.equal((await fetch(`${u}/icone-192.png`)).headers.get("content-type"), "image/png"); assert.equal((await fetch(u)).headers.get("cache-control"), "no-store");
  for (const c of ["/../package.json", "/%2e%2e/package.json", "/src/serveur/tele.ts", "/constructor"]) assert.equal((await fetch(u + c)).status, 404, c);
  assert.equal((await fetch(u, { method: "POST" })).status, 405);
  assert.equal((await fetch(u.replace("127.0.0.1", "localhost")).catch(() => ({ status: 403 }))).status, 403);
  const essai = (origin?: string, chemin = "/direct") => new Promise<string>((r) => {
    const ws = new WebSocket(u.replace("http", "ws") + chemin, { ...(origin ? { origin } : {}) });
    ws.on("open", () => { ws.terminate(); r("ouvert"); }); ws.on("error", (e) => r(e.message));
  });
  assert.equal(await essai(u), "ouvert");
  for (const o of [undefined, "https://pirate.fr", "null"]) assert.match(await essai(o), /403/);
  assert.match(await essai(u, "/autre"), /403/);
});
test("en lecture, la position ne recule pas entre deux lectures de la session", async (t) => {
  const { j, page, etats } = banc(t); j.appli = "com.google.android.youtube.tv";
  const debut = j.heure; const lire = () => ({ titre: "Film", sousTitre: null, etat: "lecture" as const, position: Math.round((j.heure - debut) / 1000), vitesse: 1 });
  Object.defineProperty(j, "media", { get: lire });
  const a = page(); await jusqua(() => etats(a, "salon").at(-1).salon?.media?.titre === "Film");
  const n = etats(a, "salon").length;
  for (let i = 0; i < 60; i++) { j.heure += 1000; await attendre(10); }
  assert.equal(etats(a, "salon").length, n);
});
test("au retour d'un spectateur, l'ancien état de la télé n'est pas montré", async (t) => {
  const { regie, page, etats } = banc(t);
  const a = page(); await jusqua(() => regie.captureActive); await jusqua(() => etats(a, "salon").at(-1).salon !== null);
  regie.retirer(a.s); await jusqua(() => !regie.captureActive); await attendre(60);
  const b = page(); assert.equal(etats(b, "etat")[0].etat, "demarrage"); assert.equal(etats(b, "salon")[0].salon, null);
});
