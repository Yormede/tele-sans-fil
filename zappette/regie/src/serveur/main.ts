import { Regie } from "./regie.ts";
import { televiseur } from "./tele.ts";
import { scrcpyServeur } from "./scrcpy.ts";
import { serveurWeb } from "./web.ts";
import { lireConfig } from "./config.ts";

const fatal = (e: unknown): never => { console.error(e instanceof Error ? e.message : e); process.exit(1); };
const { port, tele, adb, origines: publiques } = await lireConfig().catch(fatal);
await scrcpyServeur().catch(fatal);
const origines = [`http://127.0.0.1:${port}`, `http://localhost:${port}`, ...publiques];

const regie = new Regie(televiseur(tele, adb));
const http = serveurWeb(regie, () => origines);
http.on("error", (e: NodeJS.ErrnoException) => {
  console.error(e.code === "EADDRINUSE" ? `Le port ${port} est déjà pris : la régie tourne peut-être déjà.` : e.message);
  process.exit(1);
});
http.listen(port, "127.0.0.1", () => console.log(`Régie prête : ${origines.filter((o) => !o.includes("localhost")).join("  et  ")}\nCtrl+C pour arrêter.`));

let sortie = false;
async function quitter() { if (sortie) return; sortie = true; http.close(); await regie.fermer(); process.exit(0); }
process.on("SIGINT", quitter); process.on("SIGTERM", quitter); process.on("SIGHUP", quitter);
// Une erreur tardive d'une capture coupée ne doit pas faire tomber le serveur.
process.on("unhandledRejection", (e) => console.log(`Erreur ignorée : ${e instanceof Error ? e.message : e}`));
