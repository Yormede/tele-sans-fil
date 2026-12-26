import { NIVEAUX, TOUCHES, TOUCHES_VOLUME, type Demande, type Qualite, type Touche } from "../commun/actions.ts";
import { Genre, lireTrame, type Etat } from "../commun/trame.ts";
import type { Salon } from "../commun/applis.ts";
import { Lecteur } from "./lecteur.ts";

const $ = <T extends HTMLElement>(id: string) => document.getElementById(id) as T;
const cadre = $("cadre"), message = $("message"), protege = $("protege"), ouvrir = $<HTMLAnchorElement>("ouvrir"), chiffres = $("chiffres"), avisSon = $("avis-son");
const boutonSon = $<HTMLButtonElement>("son"), qualite = $<HTMLSelectElement>("qualite"), champ = $<HTMLInputElement>("texte"), directe = $<HTMLInputElement>("directe");

let ws: WebSocket | null = null, essais = 0, sonVoulu = false, relance = 0;
let dernierVu = 0, accuse = 0;
let version = "", salon: Salon | null = null, heureSalon = 0, estNoir = false, relie = false, image = false;
/** Dans Zappette, l'appli gère elle-même les pannes de réseau et sait passer au navigateur. */
const dansZappette = navigator.userAgent.includes("Zappette/");

function envoyer(d: Demande) { if (ws?.readyState === WebSocket.OPEN) ws.send(JSON.stringify(d)); }
function dire(texte: string) { message.textContent = texte; message.hidden = !texte; cadre.classList.toggle("attente", !!texte); }

const lecteur = new Lecteur($<HTMLCanvasElement>("ecran"), () => envoyer({ t: "cle" }));
lecteur.surNoir = (oui) => { if (oui !== estNoir) { estNoir = oui; montrerSalon(); } };
// Pour les mesures depuis la console du navigateur.
Object.assign(globalThis, { regie: { lecteur, mesures: lecteur.mesures } });

function connecter() {
  clearTimeout(relance);
  const s = ws = new WebSocket(`${location.protocol === "https:" ? "wss" : "ws"}://${location.host}/direct`);
  s.binaryType = "arraybuffer";
  s.onopen = () => {
    essais = 0; relie = true; actifs(); lecteur.nouvelleCapture();
    if (document.hidden) envoyer({ t: "visible", actif: false });
    if (sonVoulu) envoyer({ t: "son", actif: true });
  };
  s.onmessage = ({ data }) => {
    if (typeof data === "string") return etat(JSON.parse(data) as Etat);
    const t = lireTrame(data as ArrayBuffer);
    if (t.genre !== Genre.configVideo) { dernierVu = t.seq; accuse ||= window.setTimeout(() => { accuse = 0; envoyer({ t: "vu", seq: dernierVu }); }, 40); }
    lecteur.recevoir(t);
  };
  s.onclose = () => {
    if (s !== ws) return;
    relie = false; image = false; actifs(); montrerSalon(); dire("Connexion à la régie perdue. Nouvel essai en cours.");
    relance = window.setTimeout(connecter, Math.min(8000, 500 * 2 ** essais++));
  };
}

function etat(e: Etat) {
  switch (e.t) {
    case "etat":
      image = e.etat === "direct";
      cadre.classList.toggle("sans-image", e.etat === "pc" || e.etat === "veille");
      actifs(); montrerSalon();
      if (e.etat === "pc") { lecteur.nouvelleCapture(); dire("L'image vient du PC. La télé affiche l'écran sans fil : regarde directement sur le PC. L'écran de la télé reviendra ici dès que tu en sortiras."); }
      else if (e.etat === "demarrage") { lecteur.nouvelleCapture(); dire("Ouverture de l'écran de la télé."); }
      else if (e.etat === "direct") dire("");
      else if (e.etat === "veille") dire("La télé est en veille. Appuie sur Marche pour l'allumer.");
      else dire(`${e.detail ?? "La télé ne répond pas."} Nouvel essai en cours.`);
      break;
    case "version":
      if (version && version !== e.version) location.reload();
      version = e.version;
      break;
    case "salon": salon = e.salon; heureSalon = performance.now(); actifs(); montrerSalon(); break;
    case "reglages":
      qualite.replaceChildren(...Object.entries(NIVEAUX[e.encodeur]).map(([cle, n]) => new Option(n.nom, cle, false, cle === e.qualite)));
      $("spectateurs").textContent = e.spectateurs > 1 ? `${e.spectateurs} appareils regardent, la netteté est commune.` : "";
      break;
    case "texte":
      $("avis-texte").textContent = e.perdus.length ? `Le clavier de la télé ne sait pas écrire : ${[...new Set(e.perdus)].join(" ")}` : "";
      break;
    case "son":
      if (sonVoulu) avisSon.textContent = e.disponible ? "La télé garde son propre son. Certaines applis refusent la copie du leur." : "La télé n'a pas donné accès à son audio.";
      break;
  }
}

function actifs() {
  const bloque = salon?.volumeBloque ?? false;
  for (const b of document.querySelectorAll<HTMLButtonElement>("[data-touche]")) b.disabled = !relie || (bloque && TOUCHES_VOLUME.includes(b.dataset.touche as Touche));
  // Écrire passe par la capture : sans image, il n'y a pas de clavier.
  $<HTMLButtonElement>("envoyer").disabled = !image;
  $("avis-volume").textContent = bloque ? "Le volume se règle sur le PC pendant l'écran sans fil en mode rapide." : "";
}

/** L'image est noire : dit pourquoi, et remplace l'image par ce que la télé dit de la vidéo. */
function montrerSalon() {
  protege.hidden = !(image && estNoir);
  const lien = salon?.lien;
  $("avis-lien").textContent = !protege.hidden && lien ? "La vidéo joue normalement sur la télé. Sur cet appareil, elle s'ouvre avec ton propre compte." : "";
  if (protege.hidden) return;
  const m = salon?.media;
  $("p-raison").textContent = !salon?.video ? "L'image de la télé est noire." : salon.nom ? `${salon.nom} ne laisse pas copier son image.` : "Cette appli ne laisse pas copier son image.";
  $("p-titre").textContent = m?.titre ? [m.titre, m.sousTitre].filter(Boolean).join(", ") : "";
  const position = m?.position == null ? "" : duree(m.position + ((performance.now() - heureSalon) / 1000) * m.vitesse);
  $("p-etat").textContent = [m?.etat === "lecture" ? "En lecture" : m?.etat === "pause" ? "En pause" : "", position].filter(Boolean).join(", ");
  ouvrir.hidden = !lien;
  if (lien) { ouvrir.href = lien.url; ouvrir.textContent = lien.recherche ? `Chercher ce titre dans ${salon!.nom}` : "Ouvrir sur cet appareil"; ouvrir.setAttribute("aria-label", `${ouvrir.textContent} (${salon!.nom})`); }
}
function duree(s: number): string {
  const t = Math.max(0, Math.floor(s)), deux = (n: number) => String(n).padStart(2, "0");
  return t >= 3600 ? `${Math.floor(t / 3600)}:${deux(Math.floor(t / 60) % 60)}:${deux(t % 60)}` : `${Math.floor(t / 60)}:${deux(t % 60)}`;
}
function appuyer(t: Touche) {
  const boutons = document.querySelectorAll<HTMLButtonElement>(`[data-touche="${t}"]`);
  if (boutons[0]?.disabled) return;
  envoyer({ t: "touche", touche: t });
  for (const b of boutons) { b.classList.add("appui"); setTimeout(() => b.classList.remove("appui"), 120); }
}

for (const b of document.querySelectorAll<HTMLButtonElement>("[data-touche]")) b.addEventListener("click", () => appuyer(b.dataset.touche as Touche));

$("saisie").addEventListener("submit", (e) => { e.preventDefault(); if (champ.value) { envoyer({ t: "texte", texte: champ.value }); champ.value = ""; } });
qualite.addEventListener("change", () => envoyer({ t: "qualite", qualite: qualite.value as Qualite }));
$("plein").addEventListener("click", () => {
  const toile = $<HTMLCanvasElement>("ecran");
  if (document.fullscreenElement) void document.exitFullscreen();
  else if (cadre.requestFullscreen) void cadre.requestFullscreen().then(() => (screen.orientation as unknown as { lock?(o: string): Promise<void> }).lock?.("landscape").catch(() => {}));
  else toile.scrollIntoView();
});

boutonSon.addEventListener("click", async () => {
  if (!sonVoulu && !Lecteur.sonPossible) { avisSon.textContent = "Ce navigateur ne sait pas décoder le son. Essaie Chrome ou Edge."; return; }
  sonVoulu = !sonVoulu;
  boutonSon.setAttribute("aria-pressed", String(sonVoulu));
  boutonSon.textContent = sonVoulu ? "Couper ici" : "Écouter ici";
  avisSon.textContent = "";
  if (sonVoulu) await lecteur.activerSon(); else lecteur.couper();
  envoyer({ t: "son", actif: sonVoulu });
});

const RACCOURCIS: Record<string, Touche> = {
  ArrowUp: "haut", ArrowDown: "bas", ArrowLeft: "gauche", ArrowRight: "droite", Enter: "ok", Escape: "retour", Backspace: "retour",
  Home: "accueil", h: "accueil", " ": "lecture", "+": "volumePlus", "-": "volumeMoins", m: "muet",
};
addEventListener("keydown", (e) => {
  if (e.ctrlKey || e.altKey || e.metaKey || e.isComposing) return;
  const cible = e.target as HTMLElement;
  if (cible === champ || cible === qualite) return;
  // Un bouton atteint avec Tab garde son Entrée et son Espace.
  if ((e.key === "Enter" || e.key === " ") && cible.matches("button:focus-visible, summary, input")) return;
  if (directe.checked && (e.key.length === 1 || e.key === "Backspace" || e.key === "Enter")) {
    e.preventDefault();
    if (e.key === "Backspace") appuyer("effacer"); else if (e.key === "Enter") appuyer("entrer"); else envoyer({ t: "texte", texte: e.key });
    return;
  }
  const t = RACCOURCIS[e.key.length === 1 ? e.key.toLowerCase() : e.key];
  if (t && t in TOUCHES) { e.preventDefault(); appuyer(t); }
});
// Après un clic à la souris, le clavier doit repartir vers la télé.
document.addEventListener("click", (e) => { const b = (e.target as HTMLElement).closest("button"); if (b && !b.matches(":focus-visible")) b.blur(); });

document.addEventListener("visibilitychange", () => { envoyer({ t: "visible", actif: !document.hidden }); if (!document.hidden && ws?.readyState === WebSocket.CLOSED) connecter(); });
setInterval(() => {
  if (!protege.hidden) montrerSalon();
  const m = image ? lecteur.mesures : { ...lecteur.mesures, largeur: 0 };
  chiffres.textContent = m.largeur ? `${m.largeur} × ${m.hauteur}, ${m.ips < 0.5 ? "image fixe" : `${Math.round(m.ips)} images/s, ${m.mbits.toFixed(1).replace(".", ",")} Mbit/s`}` : "";
}, 1000);

// Le navigateur propose l'installation quand il la permet ; sinon le bouton reste caché.
const installer = $<HTMLButtonElement>("installer");
let invite: (Event & { prompt(): Promise<unknown> }) | null = null;
addEventListener("beforeinstallprompt", (e) => { e.preventDefault(); invite = e as typeof invite; installer.hidden = false; });
addEventListener("appinstalled", () => { invite = null; installer.hidden = true; });
installer.addEventListener("click", () => { void invite?.prompt(); invite = null; installer.hidden = true; });
if ("serviceWorker" in navigator && !dansZappette) navigator.serviceWorker.register("/service.js").catch(() => {});

actifs();
if (await Lecteur.possible()) connecter();
else if (dansZappette && isSecureContext) location.href = "zappette:navigateur";
else dire(isSecureContext ? "Ce navigateur ne sait pas décoder la vidéo. Essaie Chrome ou Edge à jour." : "Ouvre la régie par son adresse https, le navigateur bloque la vidéo sinon.");
