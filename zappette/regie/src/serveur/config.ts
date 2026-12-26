import { readFile } from "node:fs/promises";

export interface Config { tele: string; origines: string[]; adb: string; port: number }
const FICHIER = new URL("../../config.json", import.meta.url);

/** config.json, puis les variables d'environnement qui passent devant. */
export async function lireConfig(env: NodeJS.ProcessEnv = process.env, fichier: URL = FICHIER): Promise<Config> {
  let brut: Record<string, unknown> = {};
  try { brut = JSON.parse(await readFile(fichier, "utf8")); }
  catch (e) { if ((e as NodeJS.ErrnoException).code !== "ENOENT") throw new Error(`config.json est illisible : ${(e as Error).message}`); }
  const tele = env.REGIE_TELE ?? brut.tele;
  if (typeof tele !== "string" || !/^[\w.-]+:\d+$/.test(tele))
    throw new Error('Il manque l\'adresse de la télé. Copie config.example.json en config.json et mets-y son adresse et son port adb, par exemple "192.168.1.50:5555".');
  const port = Number(env.REGIE_PORT ?? brut.port ?? 8790);
  if (!Number.isInteger(port) || port < 1 || port > 65535) throw new Error("Le port de la régie n'est pas valable.");
  const liste = env.REGIE_ORIGINES?.split(",").filter(Boolean) ?? brut.origines ?? [];
  if (!Array.isArray(liste)) throw new Error("« origines » doit être une liste d'adresses.");
  const origines = liste.map((o) => {
    const u = URL.canParse(String(o)) ? new URL(String(o)) : null;
    if (!u || !/^https?:$/.test(u.protocol)) throw new Error(`Adresse publique non valable : ${o}`);
    return u.origin;
  });
  return { tele, origines, port, adb: env.REGIE_ADB ?? (typeof brut.adb === "string" && brut.adb ? brut.adb : "adb") };
}
