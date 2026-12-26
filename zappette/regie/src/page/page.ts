import { NIVEAUX, TOUCHES, type Demande, type Qualite, type Touche } from "../commun/actions.ts";
import { Genre, lireTrame, type Etat } from "../commun/trame.ts";
import { Lecteur } from "./lecteur.ts";

const $ = <T extends HTMLElement>(id: string) => document.getElementById(id) as T;
const cadre = $("cadre"), message = $("message"), noir = $("noir"), chiffres = $("chiffres"), avisSon = $("avis-son");
const boutonSon = $<HTMLButtonElement>("son"), qualite = $<HTMLSelectElement>("qualite"), champ = $<HTMLInputElement>("texte"), directe = $<HTMLInputElement>("directe");

let ws: WebSocket | null = null, essais = 0, sonVoulu = false, relance = 0;
let dernierVu = 0, accuse = 0;

function envoyer(d: Demande) { if (ws?.readyState === WebSocket.OPEN) ws.send(JSON.stringify(d)); }
function dire(texte: string) { message.textContent = texte; message.hidden = !texte; cadre.classList.toggle("attente", !!texte); }

const lecteur = new Lecteur($<HTMLCanvasElement>("ecran"), () => envoyer({ t: "cle" }));
lecteur.surNoir = (oui) => { noir.hidden = !oui; };
// Pour les mesures depuis la console du navigateur.
Object.assign(globalThis, { regie: { lecteur, mesures: lecteur.mesures } });

function connecter() {
  clearTimeout(relance);
  const s = ws = new WebSocket(`${location.protocol === "https:" ? "wss" : "ws"}://${location.host}/direct`);
  s.binaryType = "arraybuffer";
  s.onopen = () => {
    essais = 0; actifs(true); lecteur.nouvelleCapture();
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
    actifs(false); dire("Connexion à la régie perdue. Nouvel essai en cours.");
    relance = window.setTimeout(connecter, Math.min(8000, 500 * 2 ** essais++));
  };
}

function etat(e: Etat) {
  switch (e.t) {
    case "etat":
      if (e.etat === "demarrage") { lecteur.nouvelleCapture(); dire("Ouverture de l'écran de la télé."); }
      else if (e.etat === "direct") dire("");
      else if (e.etat === "veille") dire("La télé est en veille. Appuie sur Marche pour l'allumer.");
      else dire(`${e.detail ?? "La télé ne répond pas."} Nouvel essai en cours.`);
      break;
    case "reglages":
      qualite.replaceChildren(...Object.entries(NIVEAUX[e.encodeur]).map(([cle, n]) => new Option(`${n.nom}, ${n.taille * 9 / 16}p à ${n.images} i/s`, cle, false, cle === e.qualite)));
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

function actifs(oui: boolean) { for (const b of document.querySelectorAll<HTMLButtonElement>("[data-touche], #envoyer")) b.disabled = !oui; }
function appuyer(t: Touche) {
  envoyer({ t: "touche", touche: t });
  const b = document.querySelector(`[data-touche="${t}"]`);
  b?.classList.add("appui"); setTimeout(() => b?.classList.remove("appui"), 120);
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
  const m = lecteur.mesures;
  chiffres.textContent = m.largeur ? `${m.largeur} × ${m.hauteur}, ${m.ips < 0.5 ? "image fixe" : `${Math.round(m.ips)} images/s, ${m.mbits.toFixed(1).replace(".", ",")} Mbit/s`}` : "";
}, 1000);

actifs(false);
if (Lecteur.possible) connecter();
else dire(isSecureContext ? "Ce navigateur ne sait pas décoder la vidéo. Essaie Chrome ou Edge à jour." : "Ouvre la régie par son adresse https, le navigateur bloque la vidéo sinon.");
