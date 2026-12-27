# Installation

Aucune application prête à télécharger n'est publiée pour l'instant. Tu dois compiler le code source sur ton PC.

## Ce qu'il te faut

### Pour Écran sans fil

- **PC** : Windows 11, avec une carte ou puce graphique AMD, NVIDIA ou compatible Media Foundation (l'encodage a été essayé sur AMD et NVIDIA, pas sur Intel).
- **Télé** : Google TV ou Android TV sous **Android 11 ou plus**, acceptant les applis 32 bits (`armeabi-v7a`).
- **Outils sur le PC** :
  - Visual Studio Build Tools 2022 (`vcvars64.bat` et `cl`).
  - Git Bash (pour exécuter le script de compilation de l'appli télé).
  - JDK 21 (`JAVA_HOME`).
  - SDK Android avec la plateforme `android-36`, `build-tools` `36.0.0`, le NDK `28.2.13676358` et `adb` (platform-tools).
  - OpenSSL compilé pour `armeabi-v7a` (un dossier contenant `include/` et `armeabi-v7a/libcrypto.a`, voir [THIRD-PARTY.md](../THIRD-PARTY.md)).
  - Un keystore Android de signature et un fichier texte du même nom suivi de `.mdp` contenant son mot de passe.
- **Facultatif (mode Deuxième écran)** : le pilote **Parsec Virtual Display Driver**, à installer à part sur Windows (non inclus dans le dépôt, voir [THIRD-PARTY.md](../THIRD-PARTY.md)). Sans lui, seuls les modes **Copie** et **Haut-parleur** fonctionnent.

### Pour Zappette et la régie (facultatifs)

- **Zappette** : JDK 21, SDK Android avec la plateforme `37` et `build-tools` `36.0.0`. Téléphone sous **Android 8 ou plus** et télé sous **Android 9 ou plus** pour le lecteur `tv`.
- **Régie** : Node.js **24 ou plus**, `adb` (platform-tools), navigateur Chrome ou Edge à jour (WebCodecs), et un compte Tailscale avec HTTPS activé sur ton tailnet pour l'accès hors de chez toi. Le son de la régie demande **Android 13 ou plus** sur la télé.

---

## 1. Construire l'appli Windows (Écran sans fil)

Ouvre une invite de commandes dans le dossier `ecran-sans-fil/app`, puis lance :

```bat
construire-pc.bat pc\appli.cpp commun\crypto_win.cpp user32.lib
```

Le script appelle `vcvars64.bat` de Visual Studio Build Tools 2022 et compile l'exécutable.

**Comment savoir que ça a marché :** la commande se termine sans erreur et le fichier `ecran-sans-fil/app/build/appli.exe` existe.

---

## 2. Construire l'appli télé (Écran sans fil)

Dans Git Bash, depuis le dossier `ecran-sans-fil/app`, vérifie que `ANDROID_HOME` pointe vers ton SDK Android et `JAVA_HOME` vers ton JDK 21. Indique ensuite le dossier d'OpenSSL et le chemin de ton keystore (avec le fichier `.mdp` à côté) :

```sh
OPENSSL=chemin/openssl CLE=chemin/tele.keystore sh construire-tele.sh
```

Pour installer une version de test à côté de l'appli normale, tu peux passer `PAQUET=fr.telesansfil.recepteur.rapide`.

**Comment savoir que ça a marché :** à la fin, `apksigner verify` réussit sans erreur, les informations de l'APK affichent le paquet `fr.telesansfil.recepteur` et `native-code: 'armeabi-v7a'`, puis la taille et l'empreinte SHA-256 de `ecran-sans-fil/app/build/ecran-sans-fil.apk` s'affichent.

---

## 3. Installer sur la télé par adb

Active le débogage réseau dans les options pour développeurs de ta télé, puis connecte ton PC et installe l'APK :

```sh
adb connect ADRESSE_DE_LA_TELE:5555
adb install -r ecran-sans-fil/app/build/ecran-sans-fil.apk
```

Accepte la fenêtre d'autorisation de débogage sur l'écran de la télé si elle s'affiche.

**Comment savoir que ça a marché :** `adb install` répond `Success` et l'application **Écran sans fil** apparaît dans les applications de la télé.

---

## 4. Installer le pilote d'écran virtuel (facultatif)

Si tu veux utiliser la télé comme **Deuxième écran**, installe le **Parsec Virtual Display Driver** sur ton PC Windows.

**Comment savoir que ça a marché :** au lancement de `appli.exe`, le choix **Deuxième écran** fonctionne au clic sur **Démarrer** sans message indiquant que le pilote Parsec Virtual Display est introuvable.

---

## 5. Première association (Écran sans fil)

Règle importante : n'ouvre qu'une seule appli PC à la fois pour une même télé.

1. Connecte le PC et la télé sur le même réseau local.
2. Ouvre **Écran sans fil** sur la télé.
3. Lance `ecran-sans-fil/app/build/appli.exe` sur le PC.
4. Sur le PC, clique sur **Chercher** (ou saisis `ADRESSE_DE_LA_TELE`), puis clique sur **Associer**.
5. La télé affiche un code à 6 chiffres et les boutons **Accepter** et **Refuser**.
6. Saisis ce code sur le PC, clique sur **Valider le code**, puis appuie sur **Accepter** (OK) sur la télécommande.

**Comment savoir que ça a marché :** le PC affiche « Télé associée. Tu peux démarrer. », l'accueil de la télé passe à « PC connecté » et le bouton **Démarrer** devient actif sur le PC.

---

## 6. Zappette et régie (facultatifs)

### Compiler et installer Zappette

Dans le dossier `zappette`, copie `local.properties.example` en `local.properties` et indique le chemin de ton SDK Android avec des barres obliques `/` même sous Windows (`sdk.dir=...`). Lance ensuite :

```sh
./gradlew test :phone:assembleRelease :tv:assembleRelease
```

Sous Windows, utilise `gradlew.bat` à la place de `./gradlew`.

1. Installe `zappette/phone/build/outputs/apk/release/phone-release.apk` sur ton téléphone.
2. Installe `zappette/tv/build/outputs/apk/release/tv-release.apk` sur ta télé (avec `adb install`, par exemple).
3. Ouvre Zappette sur le téléphone, onglet **Télé**, choisis la télé trouvée ou saisis `ADRESSE_DE_LA_TELE`, puis recopie le code à 6 caractères affiché sur la télé.

Les APK générés sont signés avec ta clé debug Android. Pour les détails complets, lis [zappette/README.md](../zappette/README.md).

**Comment savoir que ça a marché :** les tests Gradle passent, les deux fichiers APK sont créés, et l'onglet **Télé** indique que la télé est associée.

### Lancer la régie

Dans le dossier `zappette/regie`, copie `config.example.json` en `config.json` et mets `ADRESSE_DE_LA_TELE:5555` dans le champ `tele`. Vérifie que `adb` est accessible dans le `PATH` (ou indique son chemin dans `adb`), puis lance :

```sh
npm ci
npm start
```

Sous Windows, après `npm ci`, tu peux aussi utiliser `zappette/Lancer-la-regie.cmd` pour lancer la régie en arrière-plan sans fenêtre (le journal est écrit dans `zappette/regie/journal.txt`).

Au premier lancement, la régie télécharge `scrcpy-server` 3.3.3 depuis GitHub et vérifie son empreinte SHA-256. Pour l'accès à distance via Tailscale et la configuration détaillée, suis [zappette/regie/README.md](../zappette/regie/README.md).

**Comment savoir que ça a marché :** le terminal affiche `Régie prête` avec l'adresse locale (port `8790` par défaut), et l'ouverture de cette adresse dans Chrome ou Edge affiche l'écran de la télé.
