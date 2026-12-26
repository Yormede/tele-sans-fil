import { Genre, type Trame } from "../commun/trame.ts";
import { Synchro } from "../commun/synchro.ts";

const FILE_DECODEUR_MAX = 12; // images en attente : au-delà on saute au direct
const NOIR = 5000;            // ms d'image noire avant d'expliquer pourquoi

export interface Mesures { ips: number; mbits: number; largeur: number; hauteur: number; sauts: number; recalages: number; ecartSonImage: number | null; reserveSon: number; paquetsSon: number; attenteDecodeur: number; dernierPts: number }

/** Décode et affiche. Demande une image clé à la régie dès qu'il faut revenir au direct. */
export class Lecteur {
  readonly mesures: Mesures = { ips: 0, mbits: 0, largeur: 0, hauteur: 0, sauts: 0, recalages: 0, ecartSonImage: null, reserveSon: 0, paquetsSon: 0, attenteDecodeur: 0, dernierPts: 0 };
  surNoir: (noir: boolean) => void = () => {};
  surPremiereImage: () => void = () => {};
  /** Appelé après chaque image dessinée, avec son horodatage : sert aux mesures. */
  surImage: ((pts: number) => void) | null = null;

  #toile: HTMLCanvasElement; #ctx: CanvasRenderingContext2D; #demanderCle: () => void;
  #decodeur: VideoDecoder | null = null; #config: Uint8Array | null = null; #codec = "";
  #attendCle = true; #derniereDemande = 0;
  #images: VideoFrame[] = [];
  #synchro = new Synchro();
  #audio: AudioContext | null = null; #gain: GainNode | null = null; #decodeurSon: AudioDecoder | null = null;
  /** Chrome recompte les horodatages du son et ignore les trous : on garde ceux de la télé, un par paquet. */
  #ptsSon: number[] = [];
  #programmes = new Set<AudioBufferSourceNode>();
  #compteImages = 0; #compteOctets = 0; #debutCompte = performance.now();
  #temoin = new OffscreenCanvas(16, 9).getContext("2d", { willReadFrequently: true })!;
  #noirDepuis = 0; #dernierTemoin = 0;

  constructor(toile: HTMLCanvasElement, demanderCle: () => void) {
    this.#toile = toile; this.#demanderCle = demanderCle;
    this.#ctx = toile.getContext("2d", { alpha: false, desynchronized: true })!;
    const boucle = () => { this.#dessiner(); requestAnimationFrame(boucle); };
    requestAnimationFrame(boucle);
  }

  static get possible() { return "VideoDecoder" in globalThis; }
  static get sonPossible() { return "AudioDecoder" in globalThis; }

  recevoir(t: Trame): void {
    this.#compteOctets += t.data.length;
    if (t.genre === Genre.son) return this.#recevoirSon(t);
    if (t.genre === Genre.configVideo) { this.#config = t.data; return; }
    const cle = t.genre === Genre.imageCle;
    if (this.#attendCle && !cle) return;
    if (cle && !this.#preparer()) return;
    const d = this.#decodeur!;
    if (d.decodeQueueSize > FILE_DECODEUR_MAX) return this.#sauter();
    let data = t.data;
    if (cle) { data = new Uint8Array(this.#config!.length + t.data.length); data.set(this.#config!); data.set(t.data, this.#config!.length); this.#attendCle = false; }
    d.decode(new EncodedVideoChunk({ type: cle ? "key" : "delta", timestamp: t.pts, data: data as Uint8Array<ArrayBuffer> }));
  }

  #preparer(): boolean {
    const codec = this.#config && codecH264(this.#config);
    if (!codec) return false;
    if (this.#decodeur?.state === "configured" && codec === this.#codec) return true;
    if (this.#decodeur && this.#decodeur.state !== "closed") this.#decodeur.close();
    const d: VideoDecoder = new VideoDecoder({
      output: (image) => {
        if (d !== this.#decodeur) return image.close();
        this.#images.push(image);
        // Sans son à suivre, rien ne sert d'attendre le prochain rafraîchissement.
        if (this.#synchro.horloge(this.#heureEntendue()) === null) this.#dessiner();
      },
      error: (e) => { if (d === this.#decodeur) { console.warn("Décodeur vidéo :", e.message); this.#decodeur = null; this.#attendCle = true; this.#cle(); } },
    });
    d.configure({ codec, optimizeForLatency: true });
    this.#decodeur = d; this.#codec = codec;
    return true;
  }

  /** Revient au direct : son et image repartent ensemble. */
  #sauter(): void {
    this.mesures.sauts++;
    this.#viderImages(); this.#couperSon(); this.#synchro.recaler();
    if (this.#decodeur && this.#decodeur.state !== "closed") this.#decodeur.close();
    this.#decodeur = null; this.#attendCle = true;
    this.#cle();
  }
  #cle() { const m = performance.now(); if (m - this.#derniereDemande > 500) { this.#derniereDemande = m; this.#demanderCle(); } }

  nouvelleCapture(): void { this.#viderImages(); this.#couperSon(); this.#synchro.nouvelleCapture(); this.#attendCle = true; }
  #viderImages() { for (const i of this.#images) i.close(); this.#images = []; }

  #heureEntendue(): number { const a = this.#audio; return a ? a.currentTime - (a.outputLatency || a.baseLatency || 0) : 0; }

  #dessiner(): void {
    this.#compter();
    const file = this.#images;
    if (!file.length) return;
    const heure = this.#heureEntendue();
    const { retirer, recaler } = this.#synchro.image(file.map((i) => i.timestamp), heure);
    if (recaler) return this.#sauter();
    if (!retirer) return;
    const image = file[retirer - 1]!;
    const premiere = this.mesures.largeur === 0;
    this.mesures.largeur = image.displayWidth; this.mesures.hauteur = image.displayHeight;
    if (this.#toile.width !== image.displayWidth || this.#toile.height !== image.displayHeight) {
      this.#toile.width = image.displayWidth; this.#toile.height = image.displayHeight;
    }
    this.#ctx.drawImage(image, 0, 0);
    const horloge = this.#synchro.horloge(heure);
    this.mesures.ecartSonImage = horloge === null ? null : (horloge - image.timestamp) / 1000;
    this.mesures.dernierPts = image.timestamp;
    this.#compteImages++;
    this.#surveillerNoir(image);
    for (const i of file.splice(0, retirer)) i.close();
    this.surImage?.(this.mesures.dernierPts);
    if (premiere) this.surPremiereImage();
  }

  #compter() {
    const m = performance.now(), duree = m - this.#debutCompte;
    this.mesures.recalages = this.#synchro.recalages;
    this.mesures.attenteDecodeur = (this.#decodeur?.decodeQueueSize ?? 0) + this.#images.length;
    if (duree < 1000) return;
    this.mesures.ips = (this.#compteImages * 1000) / duree; this.mesures.mbits = (this.#compteOctets * 8) / duree / 1000;
    this.#compteImages = this.#compteOctets = 0; this.#debutCompte = m;
  }

  #surveillerNoir(image: VideoFrame) {
    const m = performance.now();
    if (m - this.#dernierTemoin < 1000) return;
    this.#dernierTemoin = m;
    this.#temoin.drawImage(image, 0, 0, 16, 9);
    const p = this.#temoin.getImageData(0, 0, 16, 9).data;
    let noirs = 0;
    for (let i = 0; i < p.length; i += 4) if (p[i]! < 12 && p[i + 1]! < 12 && p[i + 2]! < 12) noirs++;
    // Des sous-titres ou une barre de lecture peuvent rester visibles par-dessus.
    if (noirs < 144 * 0.9) { this.#noirDepuis = 0; this.surNoir(false); return; }
    this.#noirDepuis ||= m;
    if (m - this.#noirDepuis >= NOIR) this.surNoir(true);
  }

  /** À appeler depuis un clic : les navigateurs refusent le son autrement. */
  async activerSon(): Promise<void> {
    this.#audio ??= new AudioContext({ latencyHint: "interactive", sampleRate: 48000 });
    if (!this.#gain) { this.#gain = this.#audio.createGain(); this.#gain.connect(this.#audio.destination); }
    await this.#audio.resume();
  }
  couper(): void {
    this.#couperSon(); this.#synchro.recaler();
    if (this.#decodeurSon && this.#decodeurSon.state !== "closed") this.#decodeurSon.close();
    this.#decodeurSon = null;
    void this.#audio?.suspend();
  }
  #couperSon() { for (const n of this.#programmes) { n.onended = null; n.stop(); } this.#programmes.clear(); }

  #recevoirSon(t: Trame) {
    if (this.#audio?.state !== "running") return;
    if (!this.#decodeurSon) {
      const d: AudioDecoder = new AudioDecoder({
        output: (son) => { if (d === this.#decodeurSon) this.#jouer(son, this.#ptsSon.shift() ?? son.timestamp); son.close(); },
        error: (e) => { console.warn("Décodeur audio :", e.message); if (d === this.#decodeurSon) this.#decodeurSon = null; },
      });
      d.configure({ codec: "opus", sampleRate: 48000, numberOfChannels: 2 });
      this.#decodeurSon = d; this.#ptsSon = [];
    }
    this.#ptsSon.push(t.pts);
    this.#decodeurSon.decode(new EncodedAudioChunk({ type: "key", timestamp: t.pts, data: t.data as Uint8Array<ArrayBuffer> }));
  }

  #jouer(son: AudioData, pts: number) {
    const a = this.#audio!;
    const p = this.#synchro.son(pts, son.numberOfFrames / son.sampleRate, a.currentTime);
    if (p.recale) this.#couperSon();
    const tampon = a.createBuffer(son.numberOfChannels, son.numberOfFrames, son.sampleRate);
    for (let c = 0; c < son.numberOfChannels; c++) son.copyTo(tampon.getChannelData(c), { planeIndex: c, format: "f32-planar" });
    const n = a.createBufferSource();
    n.buffer = tampon; n.playbackRate.value = p.vitesse; n.connect(this.#gain!);
    n.onended = () => this.#programmes.delete(n);
    n.start(p.heure);
    this.#programmes.add(n);
    this.mesures.paquetsSon = this.#ptsSon.length;
    this.mesures.reserveSon = p.heure - a.currentTime;
  }
}

/** Lit profil et niveau dans le SPS pour configurer WebCodecs. */
export function codecH264(config: Uint8Array): string | null {
  for (let i = 0; i + 6 < config.length; i++) {
    if (config[i] === 0 && config[i + 1] === 0 && config[i + 2] === 1 && (config[i + 3]! & 0x1f) === 7)
      return "avc1." + [config[i + 4]!, config[i + 5]!, config[i + 6]!].map((o) => o.toString(16).padStart(2, "0")).join("");
  }
  return null;
}
