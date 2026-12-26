import { execFile } from "node:child_process";
import { randomBytes } from "node:crypto";
import { promisify } from "node:util";
import { AdbServerClient, type Adb } from "@yume-chan/adb";
import { AdbScrcpyClient, AdbScrcpyExitedError, AdbScrcpyOptions3_3_3 } from "@yume-chan/adb-scrcpy";
import { AdbServerNodeTcpConnector } from "@yume-chan/adb-server-node-tcp";
import { type AndroidKeyCode, AndroidKeyEventAction, type AndroidKeyEventMeta } from "@yume-chan/scrcpy";
import { ReadableStream } from "@yume-chan/stream-extra";
import { Genre } from "../commun/trame.ts";
import { NIVEAUX, TOUCHES, type Encodeur } from "../commun/actions.ts";
import { enAzerty, estClavierAzerty, type Appui } from "../commun/azerty.ts";
import { scrcpyServeur } from "./scrcpy.ts";
import { COMMANDE_APPLI, COMMANDE_MEDIA, lireAppli, lireMedia } from "./releve.ts";
import type { Capture, Ouvrir, Televiseur } from "./regie.ts";

function delai<T>(p: Promise<T>, ms: number, message: string): Promise<T> {
  return new Promise((ok, non) => {
    const h = setTimeout(() => non(new Error(message)), ms);
    p.then(ok, non).finally(() => clearTimeout(h));
  });
}

export function televiseur(serie: string, adbExe: string): Televiseur {
  const client = new AdbServerClient(new AdbServerNodeTcpConnector({ host: "127.0.0.1", port: 5037 }));

  async function joindre(): Promise<Adb> {
    let liste;
    try { liste = await client.getDevices(["device", "offline", "unauthorized"]); }
    catch {
      // Le serveur adb n'est pas lancé (PC redémarré) : on le démarre, jamais on ne l'arrête.
      await promisify(execFile)(adbExe, ["start-server"], { windowsHide: true, timeout: 10_000 });
      liste = await client.getDevices(["device", "offline", "unauthorized"]);
    }
    const etat = liste.find((d) => d.serial === serie)?.state;
    if (etat === "unauthorized") throw new Error("La télé attend que tu autorises ce PC : regarde son écran.");
    if (etat !== "device") {
      try { await delai(client.wireless.connect(serie), 6000, ""); }
      catch (e) { if (!(e instanceof AdbServerClient.AlreadyConnectedError)) throw new Error("La télé ne répond pas. Elle est peut-être en veille profonde ou hors du réseau."); }
    }
    return client.createAdb({ serial: serie });
  }

  const demander = (adb: Adb, ...commande: string[]) => delai(adb.subprocess.noneProtocol.spawnWaitText(commande), 5000, "").catch(() => "");
  let encodeur: Encodeur | null = null;
  const ouvrir: Ouvrir = async (options, recevoir, sonDisponible, annoncer) => {
    const jar = await scrcpyServeur();
    const adb = await delai(joindre(), 20_000, "La télé ne répond pas.");
    let scrcpy: Awaited<ReturnType<typeof lancer>> | undefined;
    // Un nom par capture : en s'arrêtant, la précédente efface son fichier, parfois après l'envoi du nouveau.
    const jarTele = `/data/local/tmp/regie-${randomBytes(4).toString("hex")}.jar`;
    const pousser = () => AdbScrcpyClient.pushServer(adb, new ReadableStream<Uint8Array>({ start(c) { c.enqueue(new Uint8Array(jar)); c.close(); } }), jarTele);
    const lancer = async () => {
      if (!encodeur) {
        await pousser();
        const liste = await AdbScrcpyClient.getEncoders(adb, jarTele, new AdbScrcpyOptions3_3_3({ cleanup: false }));
        encodeur = liste.some((e) => e.type === "video" && e.codec === "h264" && e.hardwareType === "hardware") ? "materiel" : "logiciel";
        console.log(`Encodeur H.264 de la télé : ${encodeur}`);
      }
      annoncer(encodeur);
      const niveau = NIVEAUX[encodeur][options.qualite];
      await pousser();
      return AdbScrcpyClient.start(adb, jarTele, new AdbScrcpyOptions3_3_3<true>({
        video: true, videoCodec: "h264", videoBitRate: niveau.debit * 1_000_000, maxSize: niveau.taille, maxFps: niveau.images,
        videoCodecOptions: encodeur === "logiciel" ? "priority=0,latency=1,complexity=0" : "priority=0,latency=1",
        // « playback » avec copie : la télé garde son propre son (Android 13 et plus).
        audio: options.son, audioCodec: "opus", audioBitRate: 128_000, audioSource: "playback", audioDup: true,
        control: true, clipboardAutosync: false,
        // Regarder ne doit rien changer sur la télé : ni réveil, ni maintien allumé, ni extinction.
        powerOn: false, stayAwake: false, powerOffOnClose: false, showTouches: false,
      }));
    };
    const lectureClavier = Promise.all([demander(adb, "settings", "get", "secure", "default_input_method"), demander(adb, "getprop", "persist.sys.locale")]);
    const lancement = lancer();
    try { scrcpy = await delai(lancement, 15_000, "La capture n'a pas démarré à temps."); }
    catch (e) {
      lancement.then((s) => s.close(), () => {});
      await adb.close();
      throw e instanceof AdbScrcpyExitedError ? new Error(`scrcpy s'est arrêté : ${e.output.filter(Boolean).slice(-3).join(" / ")}`) : e;
    }
    const s = scrcpy;
    let finir!: (raison: string) => void;
    const fin = new Promise<string>((r) => { finir = r; });
    let ferme = false;
    const fermer = async () => {
      if (ferme) return;
      ferme = true; finir("fermée");
      await delai(s.close(), 3000, "").catch(() => {});
      await delai(Promise.resolve(adb.close()), 3000, "").catch(() => {});
    };
    const rompre = (raison: string) => { finir(raison); void fermer(); };

    async function lire<T>(flux: { getReader(): { read(): Promise<{ done: boolean; value?: T }> } }, nom: string, f: (v: T) => void) {
      try {
        const r = flux.getReader();
        for (;;) { const { done, value } = await r.read(); if (done) break; f(value as T); }
        return `${nom} terminé`;
      } catch (e) { return `${nom} : ${e instanceof Error ? e.message : e}`; }
    }
    void lire(s.output as never, "journal", (l: string) => { if (/WARN|ERROR/.test(l)) console.log(`télé : ${l}`); });
    s.exited.then(() => rompre("scrcpy terminé"), () => rompre("connexion perdue"));
    s.videoStream.then((v) => lire(v.stream as never, "image", (p: import("@yume-chan/scrcpy").ScrcpyMediaStreamPacket) => {
      if (ferme) return;
      if (p.type === "configuration") recevoir({ genre: Genre.configVideo, pts: 0, data: p.data });
      else recevoir({ genre: p.keyframe ? Genre.imageCle : Genre.image, pts: Number(p.pts ?? 0n), data: p.data });
    })).then(rompre, (e) => rompre(String(e)));
    if (options.son) s.audioStream?.then(async (a) => {
      sonDisponible(a.type === "success");
      // La fin du son seul ne coupe pas l'image.
      if (a.type === "success") await lire(a.stream as never, "son", (p: import("@yume-chan/scrcpy").ScrcpyMediaStreamPacket) => {
        if (!ferme && p.type === "data") recevoir({ genre: Genre.son, pts: Number(p.pts ?? 0n), data: p.data });
      }).then(() => { if (!ferme) sonDisponible(false); });
    }).catch(() => sonDisponible(false));

    const clavier = s.controller!;
    const azerty = estClavierAzerty(...await lectureClavier);
    const evenement = (keyCode: number, action: AndroidKeyEventAction, metaState: number) =>
      clavier.injectKeyCode({ keyCode: keyCode as AndroidKeyCode, action, metaState: metaState as AndroidKeyEventMeta, repeat: 0 });
    const appuyer = async ({ code, avec }: Appui) => {
      const modif = avec === "maj" ? { code: 59, meta: 0x41 } : avec === "altgr" ? { code: 58, meta: 0x22 } : null;
      const meta = modif?.meta ?? 0;
      // Sans pause de part et d'autre, le clavier TCL perd parfois « @ » (60 ms ne suffisent pas).
      const pause = () => avec === "altgr" ? new Promise((r) => setTimeout(r, 300)) : undefined;
      await pause();
      if (modif) await evenement(modif.code, AndroidKeyEventAction.Down, meta);
      await pause();
      await evenement(code, AndroidKeyEventAction.Down, meta);
      await evenement(code, AndroidKeyEventAction.Up, meta);
      await pause();
      if (modif) await evenement(modif.code, AndroidKeyEventAction.Up, 0);
    };
    // Une action à la fois, sinon deux textes envoyés de près se mélangent.
    let file: Promise<unknown> = Promise.resolve();
    const aLaSuite = <T>(f: () => Promise<T>): Promise<T> => { const p = file.then(f); file = p.catch(() => {}); return p; };
    const capture: Capture = {
      fin, fermer,
      touche: (t) => aLaSuite(() => appuyer({ code: TOUCHES[t] })),
      texte: (t) => aLaSuite(async () => {
        if (!azerty) { await clavier.injectText(t); return []; }
        const { appuis, perdus } = enAzerty(t);
        for (const a of appuis) await appuyer(a);
        return perdus;
      }),
      imageCle: () => clavier.resetVideo(),
    };
    return capture;
  };

  // Un seul lien pour toutes les petites commandes : le rouvrir chaque seconde coûterait plus que la commande.
  let lien: Promise<Adb> | null = null;
  async function lancer(commande: string, ms = 5000): Promise<string> {
    const l = lien ??= delai(joindre(), 10_000, "La télé ne répond pas.");
    try { return await delai(l.then((adb) => adb.subprocess.noneProtocol.spawnWaitText(commande)), ms, "La télé ne répond pas."); }
    catch (e) {
      if (lien === l) { lien = null; void l.then((adb) => adb.close()).catch(() => {}); }
      throw e;
    }
  }

  return {
    ecran: { ouvrir },
    releve: async () => lireAppli(await lancer(COMMANDE_APPLI, 3000)),
    media: async (appli) => lireMedia(await lancer(COMMANDE_MEDIA), appli),
    // Le code vient de la liste fermée TOUCHES, jamais du navigateur.
    touche: async (t) => { await lancer(`input keyevent ${TOUCHES[t]}`); },
  };
}
