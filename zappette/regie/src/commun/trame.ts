import type { Encodeur, Qualite } from "./actions.ts";
import type { Salon } from "./applis.ts";

/** Trame binaire serveur vers page : genre (1), réservé (3), numéro (4), horodatage en µs (8), données. */
export const Genre = { configVideo: 1, imageCle: 2, image: 3, son: 5 } as const;
export type Genre = (typeof Genre)[keyof typeof Genre];
export interface Trame { genre: Genre; seq: number; pts: number; data: Uint8Array }
const ENTETE = 16;

export function ecrireTrame({ genre, seq, pts, data }: Trame): Uint8Array<ArrayBuffer> {
  const sortie = new Uint8Array(ENTETE + data.length);
  const vue = new DataView(sortie.buffer);
  vue.setUint8(0, genre); vue.setUint32(4, seq >>> 0); vue.setFloat64(8, pts);
  sortie.set(data, ENTETE);
  return sortie;
}
export function lireTrame(brut: ArrayBuffer): Trame {
  const vue = new DataView(brut);
  return { genre: vue.getUint8(0) as Genre, seq: vue.getUint32(4), pts: vue.getFloat64(8), data: new Uint8Array(brut, ENTETE) };
}

export type Etat =
  | { t: "etat"; etat: "demarrage" | "direct" | "veille" | "pc" | "erreur"; detail?: string }
  /** Change quand la page servie change : une page restée ouverte sait qu'elle doit se recharger. */
  | { t: "version"; version: string }
  | { t: "salon"; salon: Salon | null }
  | { t: "reglages"; qualite: Qualite; encodeur: Encodeur; son: boolean; spectateurs: number }
  | { t: "texte"; perdus: string[] }
  | { t: "son"; disponible: boolean };
