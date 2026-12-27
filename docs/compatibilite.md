# Compatibilité

Ce tableau récapitule exactement ce qui a été vérifié sur du matériel réel, ce qui est écrit mais pas encore essayé en conditions réelles, et ce qui n'est pas pris en charge.

## État des essais

| Élément | État | Précisions |
| --- | --- | --- |
| **Télé TCL 75Q7C (Google TV, Android 14, applis 32 bits)** | Essayé | Seul modèle de télé essayé jusqu'ici. |
| **PC sous Windows 11** | Essayé | Seul système PC pris en charge pour l'appli Windows. |
| **Écran sans fil : Deuxième écran (4K 60), Copie, Haut-parleur** | Essayé | Fonctionne sur la télé d'essai. Le mode Deuxième écran demande le pilote Parsec Virtual Display. |
| **Écran sans fil : modes Rapide, Verrouillés, Film** | Essayé | Rapide : 49 à 57 ms (vraie vidéo 4K) ; Verrouillés : environ 160 ms (image de test) ; Film : environ 460 ms (dalle non comprise). |
| **Écran sans fil : menu et volume à la télécommande** | Essayé | Fonctionne sur la télé d'essai. |
| **Encodage AMD (AMF / Media Foundation) et NVIDIA (NVENC)** | Essayé | Fonctionne, y compris avec NVENC quand l'écran est branché sur une autre carte. |
| **Régie depuis un PC** | Essayé | Image, flèches, OK, Retour, Accueil, volume, texte (adaptation AZERTY TCL français), netteté, titre et position YouTube, lecture/pause, Netflix détecté comme protégé (écran noir), arrêt de la capture quand Écran sans fil passe devant. |
| **HDR10** | Écrit, partiellement vérifié | Mire HDR10 vérifiée ; pas encore essayé sur un film HDR ni vérifié de bout en bout sur la télé. |
| **Égaliseur « Même niveau que YouTube » (-14 LUFS)** | Écrit, testé sur sons fabriqués | Pas encore validé en usage complet sur la télé. |
| **Coupure réseau et perte de son sur Écran sans fil** | Écrit, simulé sur PC | Pas encore essayé en conditions réelles sur la télé. |
| **Encodage Intel (Quick Sync via Media Foundation)** | Écrit, pas essayé | Le code le prend en charge via Media Foundation, sans essai matériel à ce jour. |
| **Autres télés Google TV / Android TV (Android 11+)** | Écrit, pas essayé | Aucune autre télé que la TCL 75Q7C n'a été essayée. |
| **Appli Zappette sur téléphone (et Zappette TV)** | Écrit, testé contre une fausse télé | Jamais essayée sur un vrai téléphone. |
| **Régie : son à l'oreille, boutons Muet et Marche, autres applis protégées, accès depuis un vrai téléphone / 4G, encodeur matériel H.264 sur télé** | Écrit, pas essayé | Le son de la régie demande Android 13+. Sur la TCL 75Q7C, la télé encode par processeur (pas d'encodeur matériel H.264 exposé aux applis). |
| **Source d'image PC directe dans la régie (`Televiseur.pc`)** | Place prévue, vide | Non implémentée pour l'instant. |
| **Télés Samsung (Tizen) et LG (webOS)** | Non pris en charge | Systèmes différents d'Android TV / Google TV. |
| **Télé sous Android 10 ou moins (Écran sans fil)** | Non pris en charge | Android 11 minimum (`minSdkVersion 30`). Zappette TV demande Android 9+ ; Zappette téléphone Android 8+. |
| **Télé 64 bits sans prise en charge 32 bits (`armeabi-v7a`)** | Non pris en charge | L'APK d'Écran sans fil ne compile que pour `armeabi-v7a`. |
| **Mac ou Linux pour l'appli PC** | Non pris en charge | Pas d'appli PC hors Windows 11. |
| **Écrans PC pivotés** | Non pris en charge | Non gérés. |
| **Plusieurs applis PC ouvertes pour la même télé** | Non pris en charge | Une seule appli PC ouverte à la fois par télé. |
