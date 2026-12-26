# Écran sans fil

La télé devient un deuxième écran, une copie de l'écran ou un haut-parleur du PC, sur le réseau local.

- `commun` : protocole, chiffrement, synchronisation et récepteur, sans code propre à Windows ou Android.
- `pc` : capture, encodage matériel par AMF, NVENC ou Media Foundation (le plus rapide est choisi), son par WASAPI, interface.
- `tele` : décodage par MediaCodec, son par AAudio, écran d'accueil.
- `tests` : essais avec pertes de paquets, coupures et télé simulée.
- `essai-suite.sh`, `repete.sh` : essais muets sur une vraie télé, par adb.

## Modes

- **Rapide** : chaque image s'affiche dès qu'elle arrive. Pour travailler et bouger la souris.
- **Verrouillés** : le son et l'image avancent ensemble, avec le moins de retard possible.
- **Film** : verrouillés aussi, avec une plus grande réserve, choisie au départ et fixe pendant le film.

L'accueil de la télé permet de choisir l'usage, le mode et le volume, à la télécommande. Le HDR10 est écrit mais désactivé quand l'écran, l'encodeur ou la télé ne l'accepte pas ; il n'a pas encore été vérifié de bout en bout sur une télé.

## Sécurité

Le PC et la télé s'associent avec un code à 6 chiffres affiché par la télé (échange P-256 avec engagement). Le flux est ensuite chiffré et authentifié en AES-256-GCM. L'appli refuse les adresses hors du réseau local. Ce protocole est propre au projet et n'a pas été audité.

## Construire

PC, avec Visual Studio Build Tools 2022 :

```bat
construire-pc.bat pc\appli.cpp commun\crypto_win.cpp user32.lib
```

Télé, depuis Git Bash, avec le SDK et le NDK Android 28.2. `OPENSSL` pointe vers un dossier qui contient `include` et `armeabi-v7a/libcrypto.a`. Le mot de passe du keystore est lu dans un fichier du même nom, suivi de `.mdp`.

```sh
OPENSSL=chemin/openssl CLE=chemin/tele.keystore sh construire-tele.sh
```

## Limites connues

- Essayé sur une seule télé Google TV (Android 14). Le retard du son y est d'environ 115 ms, ce qui fixe le minimum du mode verrouillé.
- Le débit est complété jusqu'à 60 Mbit/s pendant la diffusion : à faible débit, le Wi-Fi de cette télé se figeait près de 100 ms par seconde. Réglage `fillKbps` dans `pc/moteur.hpp`, 0 pour le couper.
- Une heure en continu en 3840x2160 à 60 images/s sur la télé, mode rapide : connexion tenue, 38 ms de la capture à l'affichage prévu par Android (sans la dalle), 140 images sautées sur environ 215 900, toutes pendant deux coupures brèves du réseau.
- Mode verrouillé : environ 210 ms au départ en 3840x2160, puis 160 ms après 35 s. Essayé 13 minutes de suite avec une image de test, pas encore une heure.
- Mode Film : environ 465 ms pour l'image et 460 ms pour le son, sur 4 minutes.
- Sur la télé d'essai, une recherche de réseaux Wi-Fi demandée par une application du système revient toutes les 30 minutes. Elle fait perdre une à deux secondes de paquets, donc une pause courte. Une réserve plus grande en mode Film est en préparation.
- Quand la vidéo est seule à l'écran, l'affichage de la télé d'essai prend du retard puis se fige. L'appli garde donc une couche transparente ouverte par-dessus, avec un point invisible redessiné à chaque image. Aucun gel ensuite pendant 13 minutes, avec le volume, le menu et l'accueil utilisés.
- Image figée : l'appli relance seule le décodeur, puis la surface, puis se recrée en entier. Avec un blocage provoqué, l'image revient en 1 à 5 s.
- Coupure : la télé garde la dernière image avec « Reconnexion… » et le PC réessaie sans fin, jusqu'à un arrêt voulu. Essayé en simulation sur PC, pas encore sur une vraie télé.
- Son de la télé perdu : en mode verrouillé, l'image s'arrête avec le son et les deux repartent ensemble ; en mode rapide, l'image continue. Essayé en simulation seulement.
- « Même niveau que YouTube » vise un niveau moyen de -14 LUFS, avec un gain de -6 à +12 dB et un limiteur à -1 dBFS. Essayé sur des sons fabriqués.
- Un journal local tourne des deux côtés (deux fichiers de 2 Mo au plus) : compteurs, retards, état du Wi-Fi. Il ne contient ni image ni son, et n'est envoyé nulle part.
- Un gel d'environ 11 s a été vu une fois à l'ouverture, sans cause trouvée. Il s'est terminé seul. 28 démarrages de suite ensuite, aucun figé.
- La vraie mise en veille du PC ou de la télé n'a pas été essayée.
- Encodage essayé avec une puce AMD (AMF ou Media Foundation) et une carte NVIDIA (NVENC, y compris quand l'écran est branché sur une autre carte). Intel pas encore essayé.
- Écrans pivotés non gérés.

## Télécommande

Pendant la diffusion, le menu est dessiné par le PC dans l'image envoyée.

- **OK** : lecture ou pause de la vidéo du PC.
- **Gauche / Droite** : 10 secondes en arrière ou en avant.
- **Retour** : menu (reprendre, son et image, volume, mesures, retour à l'accueil).
- **Retour deux fois de suite** : quitter ; la vidéo du PC est mise en pause.
