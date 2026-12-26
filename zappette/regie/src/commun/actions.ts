/** Seules ces touches peuvent atteindre la télé (codes KeyEvent d'Android). */
export const TOUCHES = {
  haut: 19, bas: 20, gauche: 21, droite: 22, ok: 23,
  retour: 4, accueil: 3, lecture: 85,
  volumePlus: 24, volumeMoins: 25, muet: 164, marche: 26,
  effacer: 67, entrer: 66,
} as const;
export type Touche = keyof typeof TOUCHES;

export const DEBITS = [2, 4, 8, 16] as const;
export type Debit = (typeof DEBITS)[number];
export const TEXTE_MAX = 300;

export type Demande =
  | { t: "touche"; touche: Touche }
  | { t: "texte"; texte: string }
  | { t: "debit"; debit: Debit }
  | { t: "son"; actif: boolean }
  | { t: "visible"; actif: boolean }
  | { t: "cle" }
  | { t: "vu"; seq: number };

const CHAMPS: Record<string, string> = { touche: "touche", texte: "texte", debit: "debit", son: "actif", visible: "actif", vu: "seq" };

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
    case "debit": return DEBITS.includes(v as Debit) ? { t, debit: v as Debit } : null;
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
