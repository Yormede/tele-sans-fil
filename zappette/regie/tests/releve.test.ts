import { test } from "node:test";
import assert from "node:assert/strict";
import { COMMANDE_APPLI, COMMANDE_MEDIA, lireAppli, lireMedia } from "../src/serveur/releve.ts";
import { estRecepteur, salon, volumeBloque, type Media } from "../src/commun/applis.ts";
import { Noir, estNoire } from "../src/commun/noir.ts";

const NETFLIX = "com.netflix.ninja", YT = "com.google.android.youtube.tv";
const devant = (composant: string, eveil = "Awake") => `  mWakefulness=${eveil}\n    topResumedActivity=ActivityRecord{8c1f0e u0 ${composant} t812}\n  ResumedActivity: ActivityRecord{8c1f0e u0 ${composant} t812}\nFIN\n`;
const session = (paquet: string, etat: string, description: string, active = true) => `      Titre libre ${paquet}/Titre libre/3 (userId=0)
        ownerPid=4021, ownerUid=10122, userId=0
        package=${paquet}
        launchIntent=null
        mediaButtonReceiver=null
        active=${active}
        flags=3
        state=${etat}
        audioAttrs=AudioAttributes: usage=USAGE_MEDIA
        metadata: size=6, description=${description}
        queueTitle=null, size=0
`;
const etat = (nom: string, position: number, maj: number, speed = "1.0") => `PlaybackState {state=${nom}, position=${position}, buffered position=0, speed=${speed}, updated=${maj}, actions=823, custom actions=[], active item id=-1, error=null}`;
const dump = (...s: string[]) => `5000.00 9000.10\nMEDIA SESSION SERVICE (dumpsys media_session)\n\n    Sessions Stack - have ${s.length} sessions:\n${s.join("")}FIN\n`;

test("les commandes sont fixes et ne font que lire", () => {
  for (const c of [COMMANDE_APPLI, COMMANDE_MEDIA]) {
    for (const morceau of c.split(/[;|]/)) assert.match(morceau.trim(), /^(dumpsys (power|activity activities|media_session)|grep .*|cat \/proc\/uptime|echo FIN)$/);
    assert.doesNotMatch(c, /audio_flinger|settings|input|[>`$&]/);
  }
});
test("lit l'appli au premier plan", () => {
  assert.deepEqual(lireAppli(devant("com.netflix.ninja/.MainActivity")), { eveillee: true, appli: NETFLIX });
  assert.equal(lireAppli(devant("fr.telesansfil.recepteur.rapide/fr.telesansfil.recepteur.Ecran")).appli, "fr.telesansfil.recepteur.rapide");
  assert.equal(lireAppli("mWakefulness=Awake\r\n mResumedActivity: ActivityRecord{1 u0 a.b/.C t1}\r\nFIN\r\n").appli, "a.b");
  assert.deepEqual(lireAppli("mWakefulness=Asleep\nFIN\n"), { eveillee: false, appli: null });
});
test("dans le doute, refuse de conclure", () => {
  for (const s of ["", "FIN\n", "mWakefulness=Awake\nFIN\n", "mWakefulness=Awake\n  topResumedActivity=null\nFIN\n", devant("a.b/.C").replace("FIN", "")]) assert.throws(() => lireAppli(s), /Impossible/);
});
test("session média : titre, lecture, position avancée jusqu'à maintenant", () => {
  assert.deepEqual(lireMedia(dump(session(NETFLIX, etat("PLAYING(3)", 60_000, 4_990_000), "Le film, Épisode 2, null")), NETFLIX), { titre: "Le film", sousTitre: "Épisode 2", etat: "lecture", position: 70, vitesse: 1 });
  assert.deepEqual(lireMedia(dump(session(NETFLIX, etat("PAUSED(2)", 60_000, 1_000), "Le film, null, null")), NETFLIX), { titre: "Le film", sousTitre: null, etat: "pause", position: 60, vitesse: 0 });
  assert.equal(lireMedia(dump(session(NETFLIX, etat("3", 1000, 5_000_000), "null, null, null")), NETFLIX)?.etat, "lecture");
});
test("n'invente rien", () => {
  const rien = lireMedia(dump(session(NETFLIX, "null", "null")), NETFLIX);
  assert.deepEqual(rien, { titre: null, sousTitre: null, etat: "autre", position: null, vitesse: 0 });
  assert.equal(lireMedia(dump(session(NETFLIX, etat("PLAYING(3)", -1, 0), "A, null, null")), NETFLIX)?.position, null);
  assert.equal(lireMedia(dump(session(YT, etat("PLAYING(3)", 1, 1), "Autre appli, null, null")), NETFLIX), null);
  assert.equal(lireMedia("", NETFLIX), null);
});
test("titre avec virgules : gardé entier ; session active d'abord", () => {
  assert.equal(lireMedia(dump(session(YT, etat("PLAYING(3)", 0, 5_000_000), "Un, deux, trois, Chaîne, null")), YT)?.titre, "Un, deux, trois, Chaîne");
  assert.equal(lireMedia(dump(session(YT, etat("PLAYING(3)", 0, 0), "Vieux, null, null", false), session(YT, etat("PAUSED(2)", 0, 0), "Actuel, null, null")), YT)?.titre, "Actuel");
});
test("récepteurs et volume", () => {
  assert.ok(estRecepteur("fr.telesansfil.recepteur") && estRecepteur("fr.telesansfil.recepteur.rapide"));
  assert.equal(estRecepteur("fr.telesansfil.recepteur2"), false); assert.equal(estRecepteur(null), false);
  assert.ok(volumeBloque("fr.telesansfil.recepteur.rapide")); assert.equal(volumeBloque("fr.telesansfil.recepteur"), false);
});
test("lien : recherche quand le site en publie une, accueil sinon, rien pour une appli inconnue", () => {
  const m: Media = { titre: "L'été & moi", sousTitre: null, etat: "lecture", position: null, vitesse: 1 };
  assert.deepEqual(salon(YT, m).lien, { url: "https://www.youtube.com/results?search_query=L'%C3%A9t%C3%A9%20%26%20moi", recherche: true });
  assert.deepEqual(salon(YT, null).lien, { url: "https://www.youtube.com/", recherche: false });
  assert.deepEqual(salon(NETFLIX, m).lien, { url: "https://www.netflix.com/", recherche: false });
  assert.equal(salon("com.inconnue", m).lien, null); assert.equal(salon("com.inconnue", m).video, true); assert.equal(salon("com.inconnue", null).video, false);
  assert.equal(salon("constructor", null).nom, null);
});
test("image noire", () => {
  const image = (clairs: number) => Array.from({ length: 144 * 4 }, (_, i) => (i % 4 === 3 ? 255 : Math.floor(i / 4) < clairs ? 200 : 4));
  assert.ok(estNoire(image(0))); assert.ok(estNoire(image(14))); assert.equal(estNoire(image(15)), false); assert.equal(estNoire(image(144)), false);
});
test("noir : après 5 s, même si une seule image est arrivée", () => {
  const n = new Noir();
  n.image(true, 0); assert.equal(n.dure(4999), false); assert.equal(n.dure(5000), true);
  n.image(true, 6000); assert.equal(n.dure(6000), true);
  n.image(false, 6100); assert.equal(n.dure(20_000), false);
});
