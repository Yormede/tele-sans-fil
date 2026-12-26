/**
 * Horloge commune du son et de l'image. Le son commande : chaque paquet reçoit une heure de sortie,
 * et une image n'est montrée que lorsque le son est arrivé à son horodatage.
 * Horodatages en µs (horloge de la télé), heures en secondes (horloge de l'AudioContext).
 */
export const CIBLE = 0.08;      // réserve de son visée
const RESERVE_MAX = 0.3;        // au-delà on saute au direct
const RETARD_IMAGE_MAX = 0.25;  // image plus en retard que ça sur le son : on recale les deux
const CIBLE_MAX = 0.45;
const COUPURE = 0.3;            // plus de son depuis ce délai : l'horloge ne vaut plus rien

export type Son = { heure: number; vitesse: number; recale: boolean };

export class Synchro {
  #ancre: { pts: number; heure: number } | null = null;
  #fin = 0;
  #cible = CIBLE;
  #retards = 0;
  recalages = 0;

  get cible(): number { return this.#cible; }

  /** Heure de sortie d'un paquet de son. `recale` : jeter le son déjà programmé. */
  son(pts: number, duree: number, maintenant: number): Son {
    const reserve = this.#fin - maintenant;
    const saut = this.#ancre && Math.abs((pts - this.#ancre.pts) / 1e6 - (this.#fin - this.#ancre.heure)) > 0.1;
    if (!this.#ancre || reserve < 0 || reserve > this.#cible + RESERVE_MAX || saut) {
      const recale = this.#ancre !== null;
      if (recale) this.recalages++;
      const heure = maintenant + this.#cible;
      this.#ancre = { pts, heure };
      this.#fin = heure + duree;
      return { heure, vitesse: 1, recale };
    }
    // L'horloge de la télé et celle du PC dérivent : on rattrape sans que ça s'entende.
    const vitesse = 1 + Math.max(-0.005, Math.min(0.005, (reserve - this.#cible) * 0.1));
    const heure = this.#fin;
    this.#ancre = { pts, heure };
    this.#fin = heure + duree / vitesse;
    return { heure, vitesse, recale: false };
  }

  /** Horodatage que l'oreille entend maintenant, ou null si le son ne donne pas l'heure. */
  horloge(maintenant: number): number | null {
    if (!this.#ancre || maintenant - this.#fin > COUPURE) return null;
    return this.#ancre.pts + (Math.min(maintenant, this.#fin) - this.#ancre.heure) * 1e6;
  }

  /**
   * Parmi des images triées, donne celle à montrer et combien en retirer de la file.
   * Sans horloge : la dernière, tout de suite. `recaler` : l'image traîne, il faut tout remettre au direct.
   */
  image(pts: readonly number[], maintenant: number): { retirer: number; recaler: boolean } {
    if (pts.length === 0) return { retirer: 0, recaler: false };
    const horloge = this.horloge(maintenant);
    if (horloge === null) return { retirer: pts.length, recaler: false };
    let retirer = 0;
    while (retirer < pts.length && pts[retirer]! <= horloge) retirer++;
    // Une image bien trop en avance vient d'une autre capture ou d'une horloge périmée.
    if (retirer === 0) return pts[0]! - horloge > 1e6 ? this.#perdu(0) : { retirer: 0, recaler: false };
    const retard = (horloge - pts[retirer - 1]!) / 1e6;
    this.#retards = retard > RETARD_IMAGE_MAX ? this.#retards + 1 : 0;
    // Une image tardive isolée ne suffit pas : il en faut plusieurs de suite.
    if (this.#retards >= 5) return this.#perdu(retard);
    return { retirer, recaler: false };
  }

  #perdu(retard: number): { retirer: number; recaler: boolean } {
    this.#cible = Math.min(CIBLE_MAX, this.#cible + retard);
    this.recaler();
    return { retirer: 0, recaler: true };
  }

  /** Oublie l'horloge : le prochain son la refixe, et l'image suit en direct d'ici là. */
  recaler(): void { this.#ancre = null; this.#fin = 0; this.#retards = 0; this.recalages++; }
  nouvelleCapture(): void { this.recaler(); this.#cible = CIBLE; }
}
