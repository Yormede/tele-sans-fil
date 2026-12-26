# Écran sans fil

La télé devient un deuxième écran, une copie de l'écran ou un haut-parleur du PC, sur le réseau local.

- `commun` : protocole, chiffrement, synchronisation et récepteur, sans code propre à Windows ou Android.
- `pc` : capture, encodage matériel par Media Foundation ou NVENC (le plus rapide des deux est choisi), son par WASAPI, interface.
- `tele` : décodage par MediaCodec, son par AAudio, écran d'accueil.
- `tests` : essais avec pertes de paquets, coupures et télé simulée.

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

- Pas encore essayé sur une vraie télé.
- Encodage essayé avec une puce AMD (Media Foundation) et une carte NVIDIA (NVENC, y compris quand l'écran est branché sur une autre carte). Intel pas encore essayé.
- Écrans pivotés non gérés.
