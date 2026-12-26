import type { Media } from "../commun/applis.ts";

/**
 * Les seules commandes lancées sur la télé pour savoir ce qu'elle montre. Elles lisent, ne changent rien,
 * et ne contiennent jamais rien venu du navigateur ou de la télé.
 */
export const COMMANDE_APPLI = "dumpsys power | grep -m 1 mWakefulness=; dumpsys activity activities | grep -E 'ResumedActivity'; echo FIN";
export const COMMANDE_MEDIA = "cat /proc/uptime; dumpsys media_session; echo FIN";

export interface Releve { eveillee: boolean; appli: string | null }

/** Lève une erreur si la réponse est incomplète : sans savoir quelle appli est devant, on ne capture pas. */
export function lireAppli(sortie: string): Releve {
  const complete = /^FIN\s*$/m.test(sortie), eveil = /mWakefulness=(\w+)/.exec(sortie)?.[1];
  const ligne = (nom: string) => new RegExp(`(?:^|\\s)${nom}[=:]\\s*ActivityRecord\\{\\S+ u\\d+ ([\\w.]+)/`, "m").exec(sortie)?.[1];
  const appli = ligne("topResumedActivity") ?? ligne("mResumedActivity") ?? ligne("ResumedActivity") ?? null;
  const eveillee = eveil !== "Asleep" && eveil !== "Dozing";
  if (!complete || !eveil || (eveillee && !appli)) throw new Error("Impossible de savoir quelle appli la télé affiche.");
  return { eveillee, appli };
}

/** La session média de l'appli au premier plan. Ce que la télé ne donne pas reste à null. */
export function lireMedia(sortie: string, appli: string): Media | null {
  const uptime = Number(/^(\d+(?:\.\d+)?) /.exec(sortie)?.[1] ?? NaN) * 1000;
  // Chaque session commence par ses numéros de processus, puis son paquet.
  const sessions = sortie.split(/^\s*ownerPid=/m).slice(1).filter((s) => /^\s*package=(\S+)\s*$/m.exec(s)?.[1] === appli).map((s) => {
    const p = /^\s*state=(?:PlaybackState \{)?(.*)$/m.exec(s)?.[1] ?? "";
    const code = Number(/^state=(?:\w+\()?(\d+)/.exec(p)?.[1] ?? NaN);
    const nombre = (nom: string) => { const v = new RegExp(`(?:^|, )${nom}=(-?[\\d.]+)`).exec(p)?.[1]; return v === undefined ? null : Number(v); };
    const etat = code === 3 ? "lecture" as const : code === 2 ? "pause" as const : "autre" as const;
    const vitesse = etat === "lecture" ? nombre("speed") ?? 1 : 0;
    const brute = nombre("position"), maj = nombre("updated");
    let position = brute !== null && brute >= 0 && etat !== "autre" ? brute : null;
    // En lecture, la position date de sa dernière mise à jour : sans les deux horloges, on ne la devine pas.
    if (position !== null && vitesse) position = maj !== null && uptime >= maj ? position + (uptime - maj) * vitesse : null;
    return { active: /^\s*active=true\s*$/m.test(s), media: { ...titres(/^\s*metadata:.*?description=(.*)$/m.exec(s)?.[1]), etat, position: position === null ? null : Math.round(position / 1000), vitesse } };
  });
  const note = (s: (typeof sessions)[number]) => (s.active ? 4 : 0) + (s.media.etat === "lecture" ? 2 : s.media.etat === "pause" ? 1 : 0);
  return sessions.sort((a, b) => note(b) - note(a))[0]?.media ?? null;
}

/** Android écrit « titre, sous-titre, description ». S'il y a d'autres virgules, on ne sait pas où couper : tout reste ensemble. */
function titres(description: string | undefined): { titre: string | null; sousTitre: string | null } {
  const parts = (description ?? "").trim().split(", ");
  const net = (s: string | undefined) => (s && s !== "null" ? s.slice(0, 200) : null);
  if (parts.length <= 3) return { titre: net(parts[0]), sousTitre: net(parts[1]) };
  while (parts.at(-1) === "null" || parts.at(-1) === "") parts.pop();
  return { titre: net(parts.join(", ")), sousTitre: null };
}
