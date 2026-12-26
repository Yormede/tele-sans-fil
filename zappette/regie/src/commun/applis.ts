/** Applis vidéo reconnues sur la télé, avec leur site officiel. */
interface Appli { nom: string; site: string; /** Modèle de recherche que le site publie lui-même, sinon rien. */ recherche?: string }
export const APPLIS: Readonly<Record<string, Appli>> = {
  "com.google.android.youtube.tv": { nom: "YouTube", site: "https://www.youtube.com/", recherche: "https://www.youtube.com/results?search_query=" }, // youtube.com/opensearch
  "com.netflix.ninja": { nom: "Netflix", site: "https://www.netflix.com/" },
  "com.amazon.amazonvideo.livingroom": { nom: "Prime Video", site: "https://www.primevideo.com/" },
  "com.disney.disneyplus": { nom: "Disney+", site: "https://www.disneyplus.com/" },
  "com.crunchyroll.crunchyroid": { nom: "Crunchyroll", site: "https://www.crunchyroll.com/" },
  "com.canal.android.canal": { nom: "Canal+", site: "https://www.canalplus.com/" },
  "fr.tf1.mytf1": { nom: "TF1+", site: "https://www.tf1.fr/" },
  "fr.m6.m6replay": { nom: "M6+", site: "https://www.m6.fr/" },
  "fr.francetv.pluzz": { nom: "france.tv", site: "https://www.france.tv/" },
  "tv.arte.plus7": { nom: "Arte", site: "https://www.arte.tv/fr/", recherche: "https://www.arte.tv/fr/search/?q=" }, // SearchAction de arte.tv/fr
  "tv.twitch.android.app": { nom: "Twitch", site: "https://www.twitch.tv/", recherche: "https://www.twitch.tv/search?term=" }, // twitch.tv/opensearch.xml
};

/** L'écran sans fil du PC : ces applis ne sont jamais capturées, l'image vient déjà du PC. */
const RECEPTEUR = "fr.telesansfil.recepteur", RECEPTEUR_RAPIDE = `${RECEPTEUR}.rapide`;
export const estRecepteur = (paquet: string | null) => paquet === RECEPTEUR || paquet === RECEPTEUR_RAPIDE;
/** Le mode rapide passe le son par un chemin que changer le volume casse. */
export const volumeBloque = (paquet: string | null) => paquet === RECEPTEUR_RAPIDE;

export interface Media { titre: string | null; sousTitre: string | null; etat: "lecture" | "pause" | "autre"; /** En secondes, au moment du relevé. */ position: number | null; vitesse: number }
/** Ce que la page sait de la télé, en plus de l'image. */
export interface Salon { nom: string | null; video: boolean; media: Media | null; volumeBloque: boolean; lien: { url: string; recherche: boolean } | null }

export function salon(paquet: string | null, media: Media | null): Salon {
  const appli = paquet !== null && Object.hasOwn(APPLIS, paquet) ? APPLIS[paquet]! : null;
  const cherche = appli?.recherche && media?.titre;
  return {
    nom: appli?.nom ?? null, video: appli !== null || media?.etat === "lecture", media, volumeBloque: volumeBloque(paquet),
    lien: appli ? { url: cherche ? appli.recherche + encodeURIComponent(media!.titre!) : appli.site, recherche: !!cherche } : null,
  };
}
