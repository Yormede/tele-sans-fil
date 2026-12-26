import { createHash } from "node:crypto";
import { mkdir, readFile, writeFile } from "node:fs/promises";

const VERSION = "v3.3.3";
/** Empreinte publiée par Genymobile : github.com/Genymobile/scrcpy/releases/tag/v3.3.3 */
const SHA256 = "7e70323ba7f259649dd4acce97ac4fefbae8102b2c6d91e2e7be613fd5354be0";
const ADRESSE = `https://github.com/Genymobile/scrcpy/releases/download/${VERSION}/scrcpy-server-${VERSION}`;
const DOSSIER = new URL("../../vendor/", import.meta.url);

export function verifier(jar: Uint8Array): void {
  if (createHash("sha256").update(jar).digest("hex") !== SHA256) throw new Error("Le fichier scrcpy-server ne correspond pas à l'empreinte publiée. Supprime le dossier vendor et relance.");
}

/** Le serveur scrcpy officiel, téléchargé au premier lancement et vérifié à chaque lecture. */
export async function scrcpyServeur(dossier: URL = DOSSIER): Promise<Uint8Array> {
  const fichier = new URL(`scrcpy-server-${VERSION}`, dossier);
  let jar: Uint8Array;
  try { jar = await readFile(fichier); }
  catch {
    const r = await fetch(ADRESSE, { signal: AbortSignal.timeout(60_000) }).catch((e: Error) => { throw new Error(`Téléchargement de scrcpy-server impossible : ${e.message}`); });
    if (!r.ok) throw new Error(`Téléchargement de scrcpy-server impossible : HTTP ${r.status}`);
    jar = new Uint8Array(await r.arrayBuffer());
    verifier(jar);
    await mkdir(dossier, { recursive: true });
    await writeFile(fichier, jar);
    return jar;
  }
  verifier(jar);
  return jar;
}
