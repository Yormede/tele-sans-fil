import { Genre, ecrireTrame, type Etat } from "../commun/trame.ts";
import { Limiteur, TOUCHES_VOLUME, lireDemande, type Encodeur, type Qualite, type Touche } from "../commun/actions.ts";
import { estRecepteur, salon, volumeBloque, type Media, type Salon } from "../commun/applis.ts";
import type { Releve } from "./releve.ts";

/** Une source d'image ouverte. Celle qui ne sait pas commander la télé laisse `touche` et `texte` absents. */
export interface Capture {
  touche?(touche: Touche): Promise<void>;
  /** Rend les caractères que le clavier de la télé ne sait pas écrire. */
  texte?(texte: string): Promise<string[]>;
  imageCle(): Promise<void>;
  fermer(): Promise<void>;
  /** Se résout quand la capture s'arrête, quelle qu'en soit la raison. */
  readonly fin: Promise<string>;
}
export interface Paquet { genre: Genre; pts: number; data: Uint8Array }
export interface Options { qualite: Qualite; son: boolean }
export type Ouvrir = (options: Options, recevoir: (p: Paquet) => void, sonDisponible: (oui: boolean) => void, encodeur: (e: Encodeur) => void) => Promise<Capture>;
export interface SourceImage { ouvrir: Ouvrir }
export interface Televiseur {
  /** Capture de l'écran de la télé. Jamais ouverte quand le récepteur de l'écran sans fil est au premier plan. */
  ecran: SourceImage;
  /** Image fournie par l'appli PC « Écran sans fil », montrée à la place de la capture. Pas encore de source : la page explique. */
  pc?: SourceImage;
  releve(): Promise<Releve>;
  media(appli: string): Promise<Media | null>;
  /** Touche envoyée sans capture ouverte. */
  touche(touche: Touche): Promise<void>;
}

/** Le strict nécessaire d'un WebSocket, pour pouvoir tester sans réseau. */
export interface Lien { send(d: string | Uint8Array): void; close(): void }

const RETARD_MAX = 700;      // ms sans accusé de réception avant de sauter au direct
const SOUFFLE = 3000;        // ms avant l'arrêt de la capture, pour survivre à un rechargement de page
const SILENCE = 10_000;      // ms sans image avant de vérifier que la capture vit encore
const RYTHME = 1000;         // ms entre deux regards sur l'appli au premier plan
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
  #capture: { c: Capture; options: Options; source: SourceImage } | null = null;
  /** Dernier relevé. null : on ne sait pas ce que la télé affiche, donc on ne capture pas. */
  #releve: Releve | null = null; #lecture: Promise<Releve> | null = null;
  #media: Media | null = null; #heureMedia = 0; #salon: Salon | null = null; #heureSalon = 0;
  #veille = false; #rythme: number;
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

  constructor(tele: Televiseur, { qualite = "equilibre" as Qualite, souffle = SOUFFLE, delais = DELAIS as readonly number[], rythme = RYTHME, maintenant = () => performance.now() } = {}) {
    this.#tele = tele; this.#qualite = qualite; this.#souffle = souffle; this.#delais = delais; this.#rythme = rythme; this.#maintenant = maintenant;
    this.#chien = setInterval(() => void this.#surveiller(), 2000);
    this.#chien.unref();
  }

  get captureActive() { return this.#capture !== null; }

  ajouter(lien: Lien): Spectateur {
    const s = new Spectateur(lien);
    this.#gens.add(s);
    this.#json(s, this.#etat); this.#json(s, { t: "salon", salon: this.#salon });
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
      case "touche":
        if (TOUCHES_VOLUME.includes(d.touche) && volumeBloque(this.#releve?.appli ?? null)) return false;
        (c?.touche ? c.touche(d.touche) : this.#tele.touche(d.touche)).catch(() => {}); break;
      case "texte": if (!c?.texte) return false; c.texte(d.texte).then((perdus) => this.#json(s, { t: "texte", perdus })).catch(() => {}); break;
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

  /** D'où prendre l'image pour ce que la télé affiche. null : nulle part, la page dit pourquoi. */
  #source(): SourceImage | null {
    const r = this.#releve;
    if (!r?.eveillee) return null;
    return estRecepteur(r.appli) ? this.#tele.pc ?? null : this.#tele.ecran;
  }
  #situation() { return !this.#releve ? "inconnu" : !this.#releve.eveillee ? "veille" : this.#source() ?? "pc"; }
  #regarde(): boolean { return !this.#ferme && [...this.#gens].some((s) => s.visible || s.son); }

  /** Relit l'appli au premier plan. Deux demandes simultanées partagent la même lecture. */
  #relever(): Promise<Releve> {
    return this.#lecture ??= this.#tele.releve().then((r) => { this.#appliquer(r); return r; }).finally(() => { this.#lecture = null; });
  }
  #appliquer(r: Releve): void {
    const avant = this.#situation(), appli = this.#releve?.appli;
    this.#releve = r;
    if (r.appli !== appli) this.#media = null;
    this.#direSalon();
    // Le récepteur vient de passer devant, ou d'en partir : tout de suite, sans délai de grâce.
    if (this.#situation() !== avant) void this.#ajuster();
  }
  #direSalon(): void {
    // La session est lue moins souvent que l'appli : entre deux lectures, sa position avance.
    const maintenant = this.#maintenant(), m = this.#media;
    const media = m?.position != null ? { ...m, position: Math.round(m.position + ((maintenant - this.#heureMedia) / 1000) * m.vitesse) } : m;
    const s = this.#releve?.eveillee ? salon(this.#releve.appli, media) : null;
    // La page fait avancer la position seule : on ne la renvoie que si elle a sauté.
    const a = this.#salon?.media, b = s?.media;
    const prevue = a?.position != null ? a.position + ((maintenant - this.#heureSalon) / 1000) * a.vitesse : null;
    const saut = (prevue === null) !== (b?.position == null) || (prevue !== null && Math.abs(prevue - b!.position!) > 2);
    const sansPosition = (x: Salon | null) => JSON.stringify(x, (cle, v) => (cle === "position" ? undefined : v));
    if (!saut && sansPosition(s) === sansPosition(this.#salon)) return;
    this.#salon = s; this.#heureSalon = maintenant;
    this.#tous({ t: "salon", salon: s });
  }

  /** Suit la télé tant que quelqu'un regarde ou qu'une capture finit. */
  async #suivre(): Promise<void> {
    if (this.#veille) return;
    this.#veille = true;
    let manques = 0;
    for (let tour = 0; this.#regarde() || this.#capture; tour++) {
      try {
        const r = await this.#relever();
        manques = 0;
        if (tour % 3 === 0 && r.eveillee && r.appli) {
          const media = estRecepteur(r.appli) ? null : await this.#tele.media(r.appli).catch(() => null);
          if (this.#releve?.appli === r.appli) { this.#media = media; this.#heureMedia = this.#maintenant(); this.#direSalon(); }
        }
      } catch { if (++manques === 2) { this.#releve = null; this.#media = null; this.#direSalon(); void this.#ajuster(); } }
      await new Promise((f) => setTimeout(f, this.#rythme));
    }
    this.#veille = false;
    // Ce qu'on savait ne vaudra plus rien au retour d'un spectateur.
    this.#releve = null; this.#media = null; this.#direSalon();
    this.#changer({ t: "etat", etat: "demarrage" });
  }

  #voulu(): Options | null {
    const actifs = [...this.#gens].filter((s) => s.visible || s.son);
    return this.#regarde() ? { qualite: this.#qualite, son: actifs.some((s) => s.son) } : null;
  }

  #revoir(): void {
    if (this.#arret) { clearTimeout(this.#arret); this.#arret = null; }
    if (this.#regarde()) void this.#suivre();
    if (this.#voulu() || !this.#capture) { void this.#ajuster(); return; }
    this.#arret = setTimeout(() => { this.#arret = null; void this.#ajuster(); }, this.#souffle);
  }

  /** Amène la capture à ce que veulent les spectateurs. Un seul passage à la fois. */
  async #ajuster(): Promise<void> {
    this.#aRevoir = true;
    if (this.#enCours) return;
    this.#enCours = true;
    let echecs = 0;
    const attendre = async (e: unknown) => {
      const detail = e instanceof Error ? e.message : String(e);
      console.log(`Capture impossible : ${detail}`);
      this.#changer({ t: "etat", etat: "erreur", detail });
      const delai = this.#delais[Math.min(echecs++, this.#delais.length - 1)]!;
      await new Promise<void>((r) => { this.#reveil = r; setTimeout(r, delai); });
      this.#reveil = null;
    };
    try {
      while (this.#aRevoir || (this.#voulu() && !this.#capture && (!this.#releve || this.#source()))) {
        this.#aRevoir = false;
        const a = this.#capture;
        // Toujours un relevé frais avant d'ouvrir : le récepteur a pu passer devant entre-temps.
        if (!a && this.#voulu()) {
          try { await this.#relever(); }
          catch (e) { if (this.#ferme) return; await attendre(e); continue; }
        }
        const v = this.#voulu(), source = v && this.#source();
        if (a && (!v || !source || source !== a.source || v.qualite !== a.options.qualite || v.son !== a.options.son)) {
          this.#capture = null;
          await a.c.fermer().catch(() => {});
          this.#aRevoir = true;
          continue;
        }
        if (a || !v) continue;
        if (!source) { this.#changer({ t: "etat", etat: this.#releve?.eveillee ? "pc" : "veille" }); continue; }
        this.#changer({ t: "etat", etat: "demarrage" });
        try {
          this.#config = null;
          for (const s of this.#gens) s.attendCle = true;
          const recevoir = (p: Paquet) => { if (this.#source() === source) this.#diffuser(p); };
          const c = await source.ouvrir(v, recevoir, (disponible) => this.#tous({ t: "son", disponible }), (e) => { this.#encodeur = e; this.#annoncer(); });
          if (this.#ferme) { await c.fermer(); return; }
          this.#capture = { c, options: v, source };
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
          await attendre(e);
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
