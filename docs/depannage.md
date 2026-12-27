# Dépannage

Cette page regroupe les pannes prévues par le code et les README. Pour les détails propres à Zappette ou à la régie, consulte aussi [zappette/README.md](../zappette/README.md) et [zappette/regie/README.md](../zappette/regie/README.md).

---

## Télé introuvable

- **Cause probable :**
  - Le PC (ou le téléphone) et la télé ne sont pas sur le même réseau local.
  - L'appli **Écran sans fil** n'est pas ouverte sur la télé.
  - L'adresse saisie n'est pas une adresse de réseau local (refusée par sécurité).
  - Pour la régie : le débogage `adb` réseau n'est pas activé ou l'adresse IP de la télé a changé.
- **Quoi faire :**
  1. Vérifie que les appareils sont sur le même réseau local.
  2. Ouvre **Écran sans fil** sur la télé avant de cliquer sur **Chercher** sur le PC, ou saisis `ADRESSE_DE_LA_TELE`.
  3. Vérifie qu'une autre appli PC n'est pas déjà ouverte pour cette télé.
  4. Pour la régie, vérifie `tele` dans `zappette/regie/config.json` puis exécute `adb connect ADRESSE_DE_LA_TELE:5555` et accepte l'invite sur la télé.

---

## Code refusé

- **Cause probable :**
  - Erreur de saisie du code à 6 chiffres (Écran sans fil) ou à 6 caractères hexadécimaux (Zappette).
  - Pour Écran sans fil : l'accueil de l'appli n'est pas affiché sur la télé, deux essais ont été lancés à moins de 2 secondes d'intervalle, ou une autre association est déjà en cours.
  - Dans Écran sans fil, le code a été validé sur le PC mais **Accepter** n'a pas été pressé sur la télécommande.
- **Quoi faire :**
  1. Laisse l'écran d'accueil d'**Écran sans fil** ouvert sur la télé et clique sur **Associer** sur le PC.
  2. Tape le nouveau code à 6 chiffres sur le PC, clique sur **Valider le code**, puis appuie sur **Accepter** (OK) sur la télécommande.
  3. Pour Zappette, retape le code à 6 caractères affiché (`0` à `9`, `A` à `F`). Si la télé a été réinitialisée, refais l'association.

---

## Image figée

- **Cause probable :**
  - Le décodeur matériel ou la surface d'affichage de la télé s'est bloqué.
  - Coupure réseau : après 1,5 seconde de silence, la télé conserve la dernière image avec un panneau.
  - Débit 4K trop élevé pour le Wi-Fi de la télé.
  - Dans la régie : une image noire après 5 secondes signifie une application protégée par DRM (ou un encodeur logiciel saturé sur la télé).
- **Quoi faire :**
  1. Attends 1 à 5 secondes : Écran sans fil relance seul le décodeur, puis la surface, puis recrée la vue entière.
  2. Hors mode Film, après 4 blocages, chacun à moins de 10 minutes du précédent, le PC passe automatiquement de la 4K à `1440p`.
  3. Si la télé affiche « L'image reste bloquée », appuie sur **Accueil** sur la télécommande, puis rouvre l'appli.
  4. Pendant une coupure, choisis **Réessayer maintenant** sur la télé ou attends la reprise automatique.
  5. En mode **Film**, la définition ne baisse pas seule : baisse manuellement la **Qualité** sur le PC si ça fige.

---

## Coupures

- **Cause probable :**
  - Pertes sur le Wi-Fi, ou recherche périodique de réseaux Wi-Fi par le système de la télé (observée toutes les 30 minutes sur la télé d'essai, provoquant 1 à 2 secondes de paquets perdus).
  - Réserve insuffisante en mode **Verrouillés** ou qualité trop élevée pour la liaison.
  - Deux applis PC ouvertes en même temps pour la même télé.
- **Quoi faire :**
  1. Choisis le mode **Film** pour disposer d'une grande réserve fixe.
  2. Baisse la **Qualité** sur le PC (`4K légère, 35 Mbit/s` ou `1440p, 40 Mbit/s`).
  3. Ferme toute autre appli PC connectée à la même télé.

---

## Pas de son

- **Cause probable :**
  - Le volume de la télé ou le curseur **Volume sur la télé** sur le PC est à `0`.
  - En mode **Verrouillés**, la sortie son de la télé s'est interrompue : l'appli met alors aussi l'image en pause.
  - Dans la régie : le bouton **Écouter ici** n'a pas été cliqué, la télé est sous Android 12 ou moins (le son demande Android 13+), ou l'appli ouverte sur la télé refuse la copie de son audio.
- **Quoi faire :**
  1. Vérifie le volume sur la télé et le curseur **Volume sur la télé** dans l'appli PC (ou dans l'accueil de la télé).
  2. Si la télé affiche « Le son de la télé ne revient pas », choisis **Continuer sans son** ou **Arrêter** puis redémarre la diffusion.
  3. Dans la régie, clique sur **Écouter ici** et vérifie que la télé tourne sous Android 13 ou plus.

---

## Son en retard ou décalé

- **Cause probable :**
  - En mode **Rapide**, le son et l'image avancent indépendamment pour privilégier la réactivité de l'image.
  - En modes **Verrouillés** et **Film**, le chemin audio de la télé (environ 115 ms sur la télé d'essai) fixe le plancher de latence, ou un décalage manuel est appliqué.
  - Dans la régie : sans encodeur H.264 matériel sur la télé, trop d'images demandées s'entassent.
- **Quoi faire :**
  1. Pour regarder une vidéo avec son et image calés ensemble, passe en mode **Verrouillés** (ou **Film**).
  2. Ajuste le curseur **Décalage image** (`-100` à `+100 ms`) sur le PC en mode Verrouillés ou Film.
  3. Dans la régie, choisis une netteté plus basse (**Rapide, 360p** ou **Équilibré, 540p**).

---

## Écran virtuel absent

- **Cause probable :**
  - Le pilote **Parsec Virtual Display Driver** n'est pas installé sur le PC Windows.
  - Windows a détaché l'écran virtuel (`Win+P`) ou le pilote l'a retiré après une mise en veille.
- **Quoi faire :**
  1. Installe le pilote **Parsec Virtual Display Driver** sur le PC (voir [installation.md](installation.md)).
  2. Sans ce pilote, utilise le mode **Copie de l'écran**, qui fonctionne sans écran virtuel.
  3. Après une veille ou un changement d'affichage Windows, l'appli tente de recréer l'écran virtuel automatiquement ; si besoin, clique sur **Arrêter** puis **Démarrer**.

---

## Appli qui ne se construit pas

- **Cause probable :**
  - **PC (`construire-pc.bat`)** : Visual Studio Build Tools 2022 n'est pas installé dans `C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\`.
  - **Télé (`construire-tele.sh`)** : `OPENSSL` ou `CLE` non défini, dossier `OPENSSL` dépourvu de `include/` ou `armeabi-v7a/libcrypto.a`, fichier `CLE.mdp` manquant, ou `ANDROID_HOME` / `JAVA_HOME` ne pointant pas vers le SDK (`android-36`, `build-tools/36.0.0`, NDK `28.2.13676358`) et le JDK 21.
  - **Zappette (`gradlew`)** : fichier `local.properties` manquant ou contenant des `\` au lieu de `/` sous Windows, JDK 21 absent, ou plateforme Android `37` / `build-tools 36.0.0` manquants.
  - **Régie (`npm start`)** : Node.js inférieur à la version 24, `npm ci` non exécuté ou `config.json` absent / invalide.
- **Quoi faire :** Vérifie les versions exactes, chemins et variables d'environnement décrits dans [installation.md](installation.md).
