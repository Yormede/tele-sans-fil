import { execFile } from "node:child_process";
import { promisify } from "node:util";
import { AdbServerClient, type Adb } from "@yume-chan/adb";
import { AdbScrcpyClient, AdbScrcpyExitedError, AdbScrcpyOptions3_3_3 } from "@yume-chan/adb-scrcpy";
import { AdbServerNodeTcpConnector } from "@yume-chan/adb-server-node-tcp";
import { AndroidKeyCode, AndroidKeyEventAction, AndroidKeyEventMeta } from "@yume-chan/scrcpy";
import { ReadableStream } from "@yume-chan/stream-extra";
import { Genre } from "../commun/trame.ts";
import { TOUCHES } from "../commun/actions.ts";
import { scrcpyServeur } from "./scrcpy.ts";
import type { Capture, Ouvrir, Televiseur } from "./regie.ts";

const SUR_LA_TELE = "/data/local/tmp/regie-scrcpy.jar";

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

  const ouvrir: Ouvrir = async (options, recevoir, sonDisponible) => {
    const jar = await scrcpyServeur();
    const adb = await delai(joindre(), 20_000, "La télé ne répond pas.");
    let scrcpy: Awaited<ReturnType<typeof lancer>> | undefined;
    const lancer = async () => {
      await AdbScrcpyClient.pushServer(adb, new ReadableStream<Uint8Array>({ start(c) { c.enqueue(new Uint8Array(jar)); c.close(); } }), SUR_LA_TELE);
      return AdbScrcpyClient.start(adb, SUR_LA_TELE, new AdbScrcpyOptions3_3_3<true>({
        video: true, videoCodec: "h264", videoBitRate: options.debit * 1_000_000, maxSize: 1920, maxFps: 60,
        // « playback » avec copie : la télé garde son propre son (Android 13 et plus).
        audio: options.son, audioCodec: "opus", audioBitRate: 128_000, audioSource: "playback", audioDup: true,
        control: true, clipboardAutosync: false,
        // Regarder ne doit rien changer sur la télé : ni réveil, ni maintien allumé, ni extinction.
        powerOn: false, stayAwake: false, powerOffOnClose: false, showTouches: false,
      }));
    };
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
    const capture: Capture = {
      fin, fermer,
      async touche(t) {
        const base = { keyCode: TOUCHES[t] as AndroidKeyCode, repeat: 0, metaState: AndroidKeyEventMeta.None };
        await clavier.injectKeyCode({ ...base, action: AndroidKeyEventAction.Down });
        await clavier.injectKeyCode({ ...base, action: AndroidKeyEventAction.Up });
      },
      texte: (t) => clavier.injectText(t),
      imageCle: () => clavier.resetVideo(),
    };
    return capture;
  };

  return {
    ouvrir,
    async allumee() {
      const adb = await delai(client.createAdb({ serial: serie }), 5000, "La télé ne répond pas.");
      try { return /mWakefulness=Awake/.test(await delai(adb.subprocess.noneProtocol.spawnWaitText(["dumpsys", "power"]), 5000, "")); }
      finally { await adb.close(); }
    },
  };
}
