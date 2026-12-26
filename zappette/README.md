# Zappette

Envoyer des vidéos du téléphone vers une télé Google TV ou Android TV, et voir et commander la télé à distance.

> **English summary.** Zappette sends videos from an Android phone to a Google TV / Android TV: share a link (YouTube, Netflix, web video) or a file from your gallery and it opens on the TV. It speaks the Android TV Remote v2 protocol, so no ADB is needed for that part. `regie` is an optional small Node server that shows the TV screen in a browser (H.264, WebCodecs) and offers a remote control, meant to be reached through your own Tailscale network. The user interface is in French. Developed with a single TV, a TCL 75Q7C; other models are untested, and the régie has not been tried against a real TV yet. Never expose ADB or the régie to the internet.

| Dossier | Rôle |
| --- | --- |
| `phone` | Appli Android : cible de partage, navigateur qui repère les vidéos, vidéos du téléphone, télécommande, historique |
| `tv` | Lecteur pour la télé (Media3), ouvert par le téléphone |
| `regie` | Facultatif : page web pour voir l'écran de la télé et la commander, voir [regie/README.md](regie/README.md) |

## Ce qui a été testé

- **Télé de développement :** TCL 75Q7C, Google TV, Android 14, 32 bits. Le lecteur y est installé. Rien dans le code ne lui est réservé.
- **Tests automatiques :** l'association, l'envoi et les touches sont vérifiés contre une fausse télé, qui parle le même protocole.
- **Régie :** vérifiée avec une vidéo de synthèse dans un navigateur, **pas encore avec l'image d'une vraie télé**.
- **Pas testé :** toutes les autres télés et box. Le téléphone utilise le protocole Android TV Remote v2, celui de l'appli Google Home, donc une Google TV ou Android TV récente devrait convenir.
- **Android demandé :** 9 ou plus pour le lecteur de la télé, 8 ou plus pour le téléphone. Le son de la régie demande Android 13 ou plus sur la télé.
- Les liens d'applis (Netflix, Disney+, TF1+ et autres) supposent que l'appli est installée sur la télé et accepte ces liens. Cela peut changer d'une version à l'autre.

## Compiler

Il faut un JDK 21 et le SDK Android (plateforme 37, build-tools 36.0.0). Copie `local.properties.example` en `local.properties` et indique le chemin du SDK, puis :

    ./gradlew test :phone:assembleRelease :tv:assembleRelease      # gradlew.bat sous Windows

Les APK sont dans `phone/build/outputs/apk/release` et `tv/build/outputs/apk/release`. Ils sont signés avec ta clé debug Android. Pour les distribuer, signe-les avec ta propre clé.

Compose reste au BOM 2026.09.00 : les suivants exigent la plateforme android-37.1.

## Installer et associer

1. Installe `phone-release.apk` sur le téléphone.
2. Installe `tv-release.apk` sur la télé, par exemple avec `adb install` (débogage activé dans les options pour développeurs) ou une appli de transfert de fichiers. Le lecteur sert aux vidéos du téléphone et du web ; YouTube et les autres applis s'en passent.
3. Allume la télé, mets le téléphone sur le même réseau, ouvre Zappette, onglet Télé. Choisis la télé trouvée ou tape son adresse IP.
4. La télé affiche un code à 6 caractères : recopie-le.

Le certificat de la télé est retenu à l'association, tout autre certificat est refusé ensuite.

Pour envoyer une vidéo : Partager, puis Zappette, depuis n'importe quelle appli.

## Sécurité

- **N'expose jamais adb (port 5555) ni la régie sur internet** : pas de redirection de port sur la box, pas de tunnel public, pas de `tailscale funnel`. Qui atteint adb contrôle entièrement la télé. La régie n'a pas de mot de passe : qui l'ouvre voit l'écran et commande la télé.
- Désactive le débogage adb quand tu ne t'en sers plus.
- Pendant l'envoi d'une vidéo du téléphone, un petit serveur la rend accessible à la télé sur le réseau local.

## Limites

- **DRM :** Netflix, Prime Video, Disney+ et d'autres protègent leurs vidéos. Elles jouent normalement sur la télé, mais leur image peut sortir en noir dans la régie. Le projet ne contourne aucune protection.
- Le navigateur intégré ne lit pas les flux protégés par DRM.

## Tester contre l'implémentation de référence

    pip install androidtvremote2==0.3.3 pyopenssl
    python tools/fausse_tele.py fausse
    ZAPPETTE_FAUSSE_TELE=/chemin/complet/fausse ./gradlew :phone:testDebugUnitTest      # dans un autre terminal

Sans cette variable, le test `againstReferenceImplementation` est ignoré ; la fausse télé en Kotlin couvre le reste.

## Licence

[MIT](../LICENSE). Composants tiers : [THIRD-PARTY.md](../THIRD-PARTY.md). Projet indépendant, sans lien avec TCL, Google, Genymobile, Tailscale ni les services de streaming cités.
