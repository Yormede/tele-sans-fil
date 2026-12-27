# Architecture

Ce document décrit le fonctionnement interne d'**Écran sans fil**, de **Zappette** et de la **régie** à partir du code source.

---

## Trajet de l'image et du son (Écran sans fil)

```mermaid
flowchart TB
    subgraph PC["PC Windows 11"]
        E["Écran réel ou virtuel (Parsec VDD)"] --> C["Capture DXGI + curseur + verre Direct2D/D3D"]
        C --> ENC["Encodeur matériel (AMF, NVENC, Media Foundation) ou logiciel"]
        S["Capture son WASAPI (48 kHz, blocs 5 ms)"] --> NIV["Égaliseur -14 LUFS (option)"]
        ENC --> DEC["Découpage UDP (1360 o max) + remplissage"]
        NIV --> UDP_TX["Chiffrement AES-256-GCM (UDP 47611)"]
        DEC --> UDP_TX
    end
    UDP_TX --> UDP_RX["Réception UDP + déchiffrement + NACK"]
    subgraph TV["Google TV (Android 11+, 32 bits)"]
        UDP_RX --> ASS["Réassemblage vidéo (Assembler)"]
        UDP_RX --> PL["Tampon circulaire son (Player)"]
        ASS --> SYN["Synchronizer (Verrouillés / Film) ou direct (Rapide)"]
        PL --> SYN
        SYN --> MC["AMediaCodec + SurfaceView"]
        PL --> AA["ThreadedOut + AAudio"]
    end
```

1. **Capture vidéo (`ecran-sans-fil/app/pc/video.hpp`)** : en mode **Deuxième écran**, `VirtualDisplay` (`ecran_virtuel.hpp`) crée une sortie via le pilote Parsec Virtual Display. `Capture` lit les changements d'image avec DXGI (`IDXGIOutputDuplication`), compose le curseur et dessine les menus en verre (`feuilles.hpp`, `verre.hpp`) directement dans l'image sur la carte graphique. En HDR10, `hdr.hpp` convertit l'image linéaire scRGB vers BT.2020 PQ 10 bits (P010).
2. **Encodage (`video.hpp`, `amf.hpp`, `nvenc.hpp`)** : `Encoder::openBest` chronomètre les voies matérielles disponibles (Media Foundation, AMF direct pour AMD, NVENC direct pour NVIDIA) et garde la plus rapide. À défaut d'encodeur matériel, un encodeur logiciel prend le relais en 1080p au maximum.
3. **Capture son (`son.hpp`, `niveau.hpp`)** : `SoundCapture` enregistre la sortie par défaut via WASAPI en boucle (48 kHz, stéréo, 16 bits, blocs de 5 ms datés à la capture). L'égaliseur `Leveler` (option « Même niveau que YouTube ») ajuste le gain vers `-14 LUFS`.
4. **Transport (`lien.hpp`, `messages.hpp`, `udp.hpp`)** : les images encodées sont découpées en morceaux de `1360` octets utiles au plus (`splitVideo`), chiffrées en AES-256-GCM et envoyées sur le port UDP `47611`. Les envois d'une même image sont étalés à `500 Mbit/s` pour ne pas saturer le Wi-Fi.
5. **Réception et rendu sur la télé (`recepteur.hpp`, `tele.cpp`, `MainActivity.java`)** : `Assembler` reconstruit les images dans l'ordre et demande les paquets manquants (`kNack`). Le son va dans le tampon sans verrou `Player` (`lecteur.hpp`, 512 blocs soit 2,56 s) puis vers `AAudio` via `ThreadedOut` (`sortie.hpp`). Pour éviter un blocage du compositeur sur la télé d'essai, `QueueTrial` (`essai_file.hpp`) maintient une couche transparente `ASurfaceControl` avec un pixel mis à jour à chaque image.

---

## Rôle des dossiers et fichiers principaux

### `ecran-sans-fil/app/`

- `commun/` : code C++17 sans dépendance Windows ou Android.
  - `lien.hpp`, `crypto.hpp`, `udp.hpp` : découverte, association, canal chiffré et filtrage réseau local.
  - `messages.hpp`, `lecteur.hpp`, `sortie.hpp`, `recepteur.hpp` : format des messages, file audio temps réel et cœur du récepteur.
  - `synchro.hpp`, `horloge.hpp`, `phase.hpp`, `debit.hpp`, `niveau.hpp`, `journal.hpp` : verrouillage A/V, estimation d'horloge, calage sur le rafraîchissement, débit adaptatif, égaliseur et journaux.
- `pc/` : application Windows (`appli.cpp` pour l'interface, `moteur.hpp` pour l'orchestration, `video.hpp`, `amf.hpp`, `nvenc.hpp`, `hdr.hpp`, `son.hpp`, `ecran_virtuel.hpp`, `fenetres.hpp`, `feuilles.hpp`, `verre.hpp`, `media.hpp`, `muet.hpp`, `secours.hpp`, `local.hpp`, `journal_pc.hpp`).
- `tele/` : application Android (`MainActivity.java`, `Accueil.java`, `Verre.java`, `jni/tele.cpp`, `jni/essai_file.hpp`).
- `tests/` : tests unitaires (`test_*.cpp`), simulateurs (`fausse_tele.hpp`, `essai_boucle.cpp`, `tele_simulee.cpp`) et scripts d'essais sur télé (`essai_tele.cpp`, `essai-tele.sh`, `essai-suite.sh`, `creneau.sh`, `repete.sh`).
- `ecran-sans-fil/synchro/` : copie autonome du module de synchronisation (`synchro.hpp`, `horloge.hpp`, `test.cpp`).

### `zappette/`

- `phone/` : appli Android (découverte DNS-SD `_androidtvremote2._tcp`, TLS/association dans `core/PairingClient.kt` et `core/TvSocket.kt`, commandes dans `core/RemoteClient.kt`, routage des liens dans `core/LinkRouter.kt`, partage de fichiers locaux HTTP dans `core/FileServer.kt`, interface Compose dans `ui/Screens.kt`).
- `tv/` : lecteur Media3/ExoPlayer (`PlayerActivity.kt`, `HomeActivity.kt`, `PlayRequest.kt`).
- `regie/` : serveur Node.js/TypeScript (`src/serveur/main.ts`, `tele.ts`, `regie.ts`, `releve.ts`, `scrcpy.ts`, `web.ts`, `config.ts`), lecteur navigateur WebCodecs (`src/page/lecteur.ts`, `page.ts`), logique partagée (`src/commun/`), tests (`tests/`).
- `tools/` : outils Python (`fausse_tele.py`, `serveur_test.py`, `valeurs_reference.py`).

---

## Protocole d'Écran sans fil

- **Transport** : UDP sur le port `47611`. Le PC initie toujours les connexions, aucune règle entrante de pare-feu n'est requise sur le PC.
- **Découverte et session (`Wire`)** : découverte (`kFind`/`kHere`), association en 3 messages + confirmations (`kPair1`, `kPair2`, `kPair3`, `kPairTv`, `kPairPc`), authentification de session (`kHello`, `kChallenge`, `kAuth`), puis paquets chiffrés (`kSecure`).
- **Messages applicatifs (`Kind`)** :
  - PC vers télé : `kVideo`, `kVideoMark` (image immobile), `kAudio`, `kConfig`, `kPong`, `kBye`, `kHome` (réglages d'accueil).
  - Télé vers PC : `kPing`, `kNack` (demandes de renvoi, débit de renvoi limité à 50 Mbit/s côté PC), `kKeyRequest`, `kReport` (mesures toutes les 500 ms), `kByeTv`, `kHint` (touches de la télécommande), `kWish` (lancement depuis l'accueil).
  - `kPad` : paquets de remplissage pour le débit plancher, ignorés par la télé.

---

## Horloge commune et verrouillage

L'horloge monotone du PC (`captureUs`) est la référence commune du son et de l'image :

```mermaid
stateDiagram-v2
    [*] --> Waiting
    Waiting --> Buffering: Première image et premier son reçus
    Buffering --> Playing: Réserve >= targetUs
    Playing --> Buffering: Réserve < lowWaterUs ou décodage bloqué
    Playing --> Playing: Correction lente de vitesse du son (<= 0,5 %)
```

- **Verrouillés et Film (`synchro.hpp`)** : `Synchronizer` compare l'avance du son (`audioEnd`) et de l'image (`videoEnd`) uniquement en temps de capture. Tant que la réserve dépasse `lowWaterUs`, le son est lu avec une micro-correction de vitesse (au plus `+/- 0,5 %` via interpolation Hermite à 4 points) pour compenser la dérive des horloges sans coupure audible, et les images sont remises à `AMediaCodec_releaseOutputBufferAtTime`. Si l'un manque, les deux passent en `Buffering` jusqu'à atteindre `targetUs` (fixe et plus grande en mode **Film**).
- **Horloge de latence (`horloge.hpp`)** : `ClockEstimator` estime l'écart et la dérive entre le PC et la télé via `kPing`/`kPong` (en écartant les allers-retours lents) pour calculer les latences affichées.
- **Mode Rapide (`phase.hpp`)** : les images intermédiaires sont jetées et la plus récente est affichée tout de suite. `PhaseLock` mesure le délai jusqu'au rafraîchissement d'écran (`AChoreographer`) et décale l'envoi du PC (`shiftUs`) pour réduire l'attente à l'affichage.

---

## Débit plancher et adaptation

`RateControl` (`debit.hpp`) ajuste le débit vidéo selon le taux de perte et l'aller-retour réseau (`rtt`). Sur la télé d'essai, un faible débit réseau laissait le Wi-Fi s'endormir près de 100 ms par seconde. Pour empêcher ces pauses, le PC complète le flux avec des paquets `kPad` jusqu'au débit plancher `fillKbps` (60 Mbit/s par défaut, avec montée progressive `rampMs` au démarrage).

---

## Relances automatiques

- **Image bloquée côté télé (`recepteur.hpp`, `MainActivity.java`)** : si le décodeur reçoit des images sans rien sortir pendant 1 s (600 ms au départ en HDR10), la télé enchaîne quatre niveaux : rouvrir le décodeur, recréer la surface vidéo (`NewSurface`), recréer la vue entière (`NewView`), puis afficher un message à l'écran (`blocked = 2`). Hors mode Film, après 4 blocages, chacun à moins de 10 minutes du précédent, le PC repasse de la 4K à 1440p.
- **Plantage PC (`secours.hpp`, `muet.hpp`)** : `Rescue` (`--secours`) surveille le processus principal et le relance avec `--reprendre` en cas d'arrêt brutal après au moins 30 s. `LocalMute` (`--garde`) rétablit le son du PC quoi qu'il arrive.

---

## Zappette et régie

```mermaid
flowchart LR
    TEL["Téléphone (Zappette)"] -->|"Android TV Remote v2 (TLS 6466/6467)"| TV2["Google TV"]
    TEL -->|"HTTP local (FileServer)"| ZTV["Zappette TV (Media3)"]
    NAV["Navigateur (Chrome / Edge, WebCodecs)"] <-->|"WebSocket /direct"| REG["Régie (Node.js sur 127.0.0.1:8790)"]
    REG <-->|"adb (5037) + scrcpy-server 3.3.3"| TV2
```

La régie (`zappette/regie/src/serveur/regie.ts`) maintient une seule capture scrcpy partagée entre tous les navigateurs connectés. Elle lit l'application au premier plan toutes les secondes (`releve.ts`) et arrête immédiatement la capture dès qu'Écran sans fil est devant ou si l'état de la télé est illisible. Côté navigateur (`lecteur.ts`, `synchro.ts`), WebCodecs décode le flux H.264 et Opus en maintenant le son et l'image synchronisés, et détecte les écrans noirs prolongés (DRM).
