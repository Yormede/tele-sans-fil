/** Seules ces touches peuvent atteindre la télé (codes KeyEvent d'Android). */
export const TOUCHES = {
  haut: 19, bas: 20, gauche: 21, droite: 22, ok: 23,
  retour: 4, accueil: 3, lecture: 85, reculer: 89, avancer: 90,
  volumePlus: 24, volumeMoins: 25, muet: 164, marche: 26,
  effacer: 67, entrer: 66,
} as const;
export type Touche = keyof typeof TOUCHES;
export const TOUCHES_VOLUME: readonly Touche[] = ["volumePlus", "volumeMoins", "muet"];

export interface Niveau { nom: string; taille: number; images: number; debit: number }
/**
 * Sans encodeur H.264 matériel, la télé encode avec son processeur. Au-delà de sa capacité, les images
 * s'entassent (17 en file, plus de 2 s de retard sur une TCL 75Q7C) : on en demande moins qu'elle ne sait en faire.
 */
export const NIVEAUX = {
  logiciel: { rapide: { nom: "Rapide", taille: 640, images: 25, debit: 4 }, equilibre: { nom: "Équilibré", taille: 960, images: 15, debit: 6 }, net: { nom: "Net", taille: 1280, images: 8, debit: 8 }, fin: { nom: "Très net", taille: 1920, images: 4, debit: 12 } },
  materiel: { rapide: { nom: "Léger", taille: 1280, images: 30, debit: 2 }, equilibre: { nom: "Normal", taille: 1920, images: 60, debit: 4 }, net: { nom: "Net", taille: 1920, images: 60, debit: 8 }, fin: { nom: "Très net", taille: 1920, images: 60, debit: 16 } },
} as const satisfies Record<string, Record<string, Niveau>>;
export type Encodeur = keyof typeof NIVEAUX;
export type Qualite = keyof (typeof NIVEAUX)["logiciel"];
export const TEXTE_MAX = 300;

export type Demande =
  | { t: "touche"; touche: Touche }
  | { t: "texte"; texte: string }
  | { t: "qualite"; qualite: Qualite }
  | { t: "son"; actif: boolean }
  | { t: "visible"; actif: boolean }
  | { t: "cle" }
  | { t: "vu"; seq: number };

const CHAMPS: Record<string, string> = { touche: "touche", texte: "texte", qualite: "qualite", son: "actif", visible: "actif", vu: "seq" };

/** Rend la demande si elle est exactement dans la liste, sinon null. Rien d'autre n'est accepté du navigateur. */
export function lireDemande(brut: string): Demande | null {
  if (brut.length > 2000) return null;
  let o: unknown;
  try { o = JSON.parse(brut); } catch { return null; }
  if (typeof o !== "object" || o === null || Array.isArray(o)) return null;
  const { t, ...reste } = o as Record<string, unknown>;
  if (typeof t !== "string") return null;
  const cles = Object.keys(reste);
  if (t === "cle") return cles.length === 0 ? { t } : null;
  if (!Object.hasOwn(CHAMPS, t) || cles.length !== 1 || cles[0] !== CHAMPS[t]) return null;
  const v = reste[cles[0]!];
  switch (t) {
    case "touche": return typeof v === "string" && Object.hasOwn(TOUCHES, v) ? { t, touche: v as Touche } : null;
    case "texte": return typeof v === "string" && v.length > 0 && v.length <= TEXTE_MAX && !/[\p{Cc}\p{Cs}]/u.test(v) ? { t, texte: v } : null;
    case "qualite": return typeof v === "string" && Object.hasOwn(NIVEAUX.logiciel, v) ? { t, qualite: v as Qualite } : null;
    case "son": case "visible": return typeof v === "boolean" ? { t, actif: v } : null;
    case "vu": return Number.isInteger(v) && (v as number) >= 0 && (v as number) <= 0xffffffff ? { t, seq: v as number } : null;
  }
  return null;
}

/** Au plus [max] actions par seconde et par navigateur. */
export class Limiteur {
  #jetons: number; #dernier = 0; #max: number;
  constructor(max = 30) { this.#max = max; this.#jetons = max; }
  passe(maintenant: number): boolean {
    this.#jetons = Math.min(this.#max, this.#jetons + ((maintenant - this.#dernier) / 1000) * this.#max);
    this.#dernier = maintenant;
    if (this.#jetons < 1) return false;
    this.#jetons--;
    return true;
  }
}

/** Origin et Host doivent désigner la régie elle-même : bloque les autres sites et le DNS rebinding. */
export function origineAdmise(origine: string | undefined, hote: string | undefined, admises: readonly string[]): boolean {
  return origine !== undefined && admises.includes(origine) && hoteAdmis(hote, admises) && new URL(origine).host === hote;
}
export function hoteAdmis(hote: string | undefined, admises: readonly string[]): boolean {
  return hote !== undefined && admises.some((a) => new URL(a).host === hote);
}
