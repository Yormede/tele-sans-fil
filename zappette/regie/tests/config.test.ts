import { test } from "node:test";
import assert from "node:assert/strict";
import { mkdtemp, writeFile } from "node:fs/promises";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { pathToFileURL } from "node:url";
import { lireConfig } from "../src/serveur/config.ts";
import { verifier } from "../src/serveur/scrcpy.ts";

const ecrire = async (texte: string) => { const f = join(await mkdtemp(join(tmpdir(), "regie-")), "config.json"); await writeFile(f, texte); return pathToFileURL(f); };
const absent = pathToFileURL(join(tmpdir(), "regie-absent", "config.json"));

test("sans adresse de télé, dit quoi faire", async () => { await assert.rejects(lireConfig({}, absent), /config\.example\.json/); });
test("lit le fichier, l'environnement passe devant", async () => {
  const f = await ecrire('{"tele":"192.168.1.50:5555","origines":["https://mon-pc.exemple.ts.net:8443/"],"port":9000}');
  assert.deepEqual(await lireConfig({}, f), { tele: "192.168.1.50:5555", origines: ["https://mon-pc.exemple.ts.net:8443"], port: 9000, adb: "adb" });
  const c = await lireConfig({ REGIE_TELE: "192.168.1.51:5555", REGIE_ORIGINES: "", REGIE_PORT: "9001" }, f);
  assert.deepEqual([c.tele, c.origines, c.port], ["192.168.1.51:5555", [], 9001]);
});
test("refuse une configuration bancale", async () => {
  await assert.rejects(lireConfig({}, await ecrire("{")), /illisible/);
  await assert.rejects(lireConfig({ REGIE_TELE: "192.168.1.50; reboot" }, absent));
  await assert.rejects(lireConfig({ REGIE_TELE: "192.168.1.50:5555", REGIE_ORIGINES: "nimporte" }, absent), /non valable/);
});
test("un scrcpy-server modifié est refusé", () => { assert.throws(() => verifier(new Uint8Array([1, 2, 3])), /empreinte/); });
