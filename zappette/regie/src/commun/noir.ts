const ATTENTE = 5000; // ms d'image noire avant de le dire

/** Image presque entièrement noire. Des sous-titres ou une barre de lecture peuvent rester visibles par-dessus. */
export function estNoire(rgba: ArrayLike<number>): boolean {
  let noirs = 0;
  for (let i = 0; i < rgba.length; i += 4) if (rgba[i]! < 12 && rgba[i + 1]! < 12 && rgba[i + 2]! < 12) noirs++;
  return noirs >= (rgba.length / 4) * 0.9;
}

/** Un écran fixe n'envoie plus d'images : la durée se compte depuis la première image noire, sans en attendre d'autre. */
export class Noir {
  #depuis: number | null = null;
  image(noire: boolean, maintenant: number) { this.#depuis = noire ? this.#depuis ?? maintenant : null; }
  oublier() { this.#depuis = null; }
  dure(maintenant: number) { return this.#depuis !== null && maintenant - this.#depuis >= ATTENTE; }
}
