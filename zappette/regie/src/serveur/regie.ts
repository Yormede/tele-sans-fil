import { Genre, ecrireTrame, type Etat } from "../commun/trame.ts";
import { Limiteur, lireDemande, type Encodeur, type Qualite, type Touche } from "../commun/actions.ts";

/** Une capture en cours sur la télé. */
export interface Capture {
  touche(touche: Touche): Promise<void>;
  /** Rend les caractères que le clavier de la télé ne sait pas écrire. */
  texte(texte: string): Promise<string[]>;
  imageCle(): Promise<void>;
  fermer(): Promise<void>;
  /** Se résout quand la capture s'arrête, quelle qu'en soit la raison. */
  readonly fin: Promise<string>;
}
export interface Paquet { genre: Genre; pts: number; data: Uint8Array }
export interface Options { qualite: Qualite; son: boolean }
export type Ouvrir = (options: Options, recevoir: (p: Paquet) => void, sonDisponible: (oui: boolean) => void, encodeur: (e: Encodeur) => void) => Promise<Capture>;
export type Televiseur = { ouvrir: Ouvrir; allumee: () => Promise<boolean> };

/** Le strict nécessaire d'un WebSocket, pour pouvoir tester sans réseau. */
export interface Lien { send(d: string | Uint8Array): void; close(): void }

const RETARD_MAX = 700;      // ms sans accusé de réception avant de sauter au direct
const SOUFFLE = 3000;        // ms avant l'arrêt de la capture, pour survivre à un rechargement de page
const SILENCE = 10_000;      // ms sans image avant de vérifier que la capture vit encore
const DELAIS = [1000, 2000, 5000, 10_000];

export class Spectateur {
  visible = true; son = false;
  /** Vrai tant qu'on ne lui envoie plus d'images : on attend qu'il ait rattrapé, puis une image clé. */
  attendCle = true;
  readonly limiteur = new Limiteur();
  #enVol: { seq: number; heure: number }[] = [];
  readonly lien: Lien;
  constructor(lien: Lien) { this.lien = lien; }
  envoye(seq: number, heure: number) { this.#enVol.push({ seq, heure }); }
  vu(seq: number) { const i = this.#enVol.findLastIndex((e) => e.seq <= seq); if (i >= 0) this.#enVol.splice(0, i + 1); }
  retard(maintenant: number) { return this.#enVol[0] ? maintenant - this.#enVol[0].heure : 0; }
  get aJour() { return this.#enVol.length === 0; }
}

export class Regie {
  #tele: Televiseur;
  #gens = new Set<Spectateur>();
  #qualite: Qualite; #encodeur: Encodeur = "logiciel";
  #capture: { c: Capture; options: Options } | null = null;
  #config: Uint8Array | null = null;
  #seq = 0;
  #etat: Etat = { t: "etat", etat: "demarrage" };
  #enCours = false; #aRevoir = false; #ferme = false;
  #reveil: (() => void) | null = null;
  #arret: NodeJS.Timeout | null = null;
  #derniereCle = 0; #derniereImage = 0;
  #chien: NodeJS.Timeout;
  #maintenant: () => number;
  #souffle: number; #delais: readonly number[];

  constructor(tele: Televiseur, { qualite = "equilibre" as Qualite, souffle = SOUFFLE, delais = DELAIS as readonly number[], maintenant = () => performance.now() } = {}) {
    this.#tele = tele; this.#qualite = qualite; this.#souffle = souffle; this.#delais = delais; this.#maintenant = maintenant;
    this.#chien = setInterval(() => void this.#surveiller(), 2000);
    this.#chien.unref();
  }

  get captureActive() { return this.#capture !== null; }

  ajouter(lien: Lien): Spectateur {
    const s = new Spectateur(lien);
    this.#gens.add(s);
    this.#json(s, this.#etat);
    this.#revoir(); this.#annoncer(); this.#demanderCle();
    return s;
  }
  retirer(s: Spectateur): void { if (this.#gens.delete(s)) { this.#revoir(); this.#annoncer(); } }

  /** Traite un message du navigateur. Rend false si la demande est refusée. */
  message(s: Spectateur, brut: string): boolean {
    const d = lireDemande(brut);
    if (!d) return false;
    switch (d.t) {
      case "vu": s.vu(d.seq); return true;
      case "visible":
        s.visible = d.actif; s.attendCle = true;
        this.#revoir(); if (d.actif) this.#demanderCle();
        return true;
    }
    if (!s.limiteur.passe(this.#maintenant())) return false;
    const c = this.#capture?.c;
    switch (d.t) {
      case "cle": s.attendCle = true; this.#demanderCle(); break;
      case "touche": if (!c) return false; c.touche(d.touche).catch(() => {}); break;
      case "texte": if (!c) return false; c.texte(d.texte).then((perdus) => this.#json(s, { t: "texte", perdus })).catch(() => {}); break;
      case "son": s.son = d.actif; this.#revoir(); this.#annoncer(); break;
      case "qualite": this.#qualite = d.qualite; this.#revoir(); this.#annoncer(); break;
    }
    return true;
  }

  async fermer(): Promise<void> {
    this.#ferme = true;
    clearInterval(this.#chien); if (this.#arret) clearTimeout(this.#arret);
    for (const s of this.#gens) s.lien.close();
    this.#gens.clear();
    this.#reveil?.();
    const c = this.#capture; this.#capture = null;
    await c?.c.fermer();
  }

  #voulu(): Options | null {
    const actifs = [...this.#gens].filter((s) => s.visible || s.son);
    return actifs.length && !this.#ferme ? { qualite: this.#qualite, son: actifs.some((s) => s.son) } : null;
  }

  #revoir(): void {
    if (this.#arret) { clearTimeout(this.#arret); this.#arret = null; }
    if (this.#voulu() || !this.#capture) { void this.#ajuster(); return; }
    this.#arret = setTimeout(() => { this.#arret = null; void this.#ajuster(); }, this.#souffle);
  }

  /** Amène la capture à ce que veulent les spectateurs. Un seul passage à la fois. */
  async #ajuster(): Promise<void> {
    this.#aRevoir = true;
    if (this.#enCours) return;
    this.#enCours = true;
    let echecs = 0;
    try {
      while (this.#aRevoir || (this.#voulu() && !this.#capture)) {
        this.#aRevoir = false;
        const v = this.#voulu();
        const a = this.#capture;
        if (a && (!v || v.qualite !== a.options.qualite || v.son !== a.options.son)) {
          this.#capture = null;
          await a.c.fermer().catch(() => {});
          this.#aRevoir = true;
          continue;
        }
        if (a || !v) continue;
        if (this.#etat.t === "etat" && this.#etat.etat !== "veille") this.#changer({ t: "etat", etat: "demarrage" });
        try {
          this.#config = null;
          for (const s of this.#gens) s.attendCle = true;
          const c = await this.#tele.ouvrir(v, (p) => this.#diffuser(p), (disponible) => this.#tous({ t: "son", disponible }), (e) => { this.#encodeur = e; this.#annoncer(); });
          if (this.#ferme) { await c.fermer(); return; }
          this.#capture = { c, options: v };
          this.#derniereImage = this.#maintenant();
          echecs = 0;
          void c.fin.then((raison) => {
            if (this.#capture?.c !== c) return;
            this.#capture = null;
            console.log(`Capture interrompue : ${raison}`);
            this.#revoir();
          });
          this.#aRevoir = true;
        } catch (e) {
          if (this.#ferme) return;
          const detail = e instanceof Error ? e.message : String(e);
          console.log(`Capture impossible : ${detail}`);
          this.#changer({ t: "etat", etat: "erreur", detail });
          const delai = this.#delais[Math.min(echecs++, this.#delais.length - 1)]!;
          await new Promise<void>((r) => { this.#reveil = r; setTimeout(r, delai); });
          this.#reveil = null;
        }
      }
    } finally { this.#enCours = false; }
  }

  #diffuser(p: Paquet): void {
    const maintenant = this.#maintenant();
    if (p.genre === Genre.configVideo) this.#config = p.data;
    const image = p.genre === Genre.imageCle || p.genre === Genre.image;
    if (image) { this.#derniereImage = maintenant; if (this.#etat.t === "etat" && this.#etat.etat !== "direct") this.#changer({ t: "etat", etat: "direct" }); }
    let trame: Uint8Array | null = null;
    let demander = false;
    const seq = this.#seq = (this.#seq + 1) >>> 0;
    for (const s of this.#gens) {
      if (p.genre === Genre.son) { if (!s.son || s.retard(maintenant) > RETARD_MAX) continue; }
      else {
        if (p.genre === Genre.configVideo) continue; // jointe à l'image clé
        if (!s.visible) continue;
        if (!s.attendCle && s.retard(maintenant) > RETARD_MAX) s.attendCle = true;
        if (s.attendCle) {
          if (!s.aJour) continue;
          if (p.genre !== Genre.imageCle) { demander = true; continue; }
          s.attendCle = false;
          if (this.#config) s.lien.send(ecrireTrame({ genre: Genre.configVideo, seq, pts: p.pts, data: this.#config }));
        }
      }
      s.envoye(seq, maintenant);
      s.lien.send(trame ??= ecrireTrame({ ...p, seq }));
    }
    if (demander) this.#demanderCle();
  }

  #demanderCle(): void {
    const maintenant = this.#maintenant();
    if (!this.#capture || maintenant - this.#derniereCle < 1000) return;
    this.#derniereCle = maintenant;
    this.#capture.c.imageCle().catch(() => {});
  }

  /** Un écran fixe n'envoie plus rien : on demande une image avant de conclure à une panne. */
  async #surveiller(): Promise<void> {
    const a = this.#capture;
    if (!a || ![...this.#gens].some((s) => s.visible)) { this.#derniereImage = this.#maintenant(); return; }
    const silence = this.#maintenant() - this.#derniereImage;
    if (silence < SILENCE) return;
    if (silence < SILENCE + 5000) { this.#demanderCle(); return; }
    const allumee = await this.#tele.allumee().catch(() => null);
    if (this.#capture !== a) return;
    if (allumee === false) { this.#derniereImage = this.#maintenant() - SILENCE; this.#changer({ t: "etat", etat: "veille" }); return; }
    this.#capture = null;
    console.log("Plus d'image : la capture est relancée.");
    await a.c.fermer().catch(() => {});
    this.#revoir();
  }

  #changer(e: Etat) { if (JSON.stringify(e) !== JSON.stringify(this.#etat)) { this.#etat = e; this.#tous(e); } }
  #annoncer() { this.#tous({ t: "reglages", qualite: this.#qualite, encodeur: this.#encodeur, son: [...this.#gens].some((s) => s.son), spectateurs: this.#gens.size }); }
  #tous(e: Etat) { for (const s of this.#gens) this.#json(s, e); }
  #json(s: Spectateur, e: Etat) { s.lien.send(JSON.stringify(e)); }
}
