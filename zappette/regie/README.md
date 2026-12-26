# Régie

Voir l'écran de la télé et la commander depuis un navigateur, sur un téléphone ou un PC, à travers Tailscale.

## Il te faut

- Un PC allumé sur le même réseau que la télé, avec Node.js 24 ou plus et `adb` (platform-tools d'Android).
- Le débogage adb par le réseau activé sur la télé, et ce PC autorisé : `adb connect 192.168.1.50:5555`, puis accepter sur l'écran.
- Un navigateur avec WebCodecs : Chrome ou Edge à jour.

## Lancer

Copie `config.example.json` en `config.json`, mets l'adresse de ta télé dans `tele`, puis :

    npm ci          # la première fois
    npm start       # http://127.0.0.1:8790, Ctrl+C pour arrêter

Au premier lancement, le serveur scrcpy officiel est téléchargé chez Genymobile. Son empreinte SHA-256 est vérifiée à chaque usage.

| `config.json` | Variable | Rôle |
| --- | --- | --- |
| `tele` | `REGIE_TELE` | Adresse et port adb de la télé, obligatoire |
| `origines` | `REGIE_ORIGINES` | Adresses https par lesquelles on ouvre la page (séparées par des virgules dans la variable) |
| `adb` | `REGIE_ADB` | Chemin d'adb s'il n'est pas dans le PATH |
| `port` | `REGIE_PORT` | Port local, 8790 par défaut |

## Y accéder de partout avec Tailscale

Le serveur n'écoute que sur 127.0.0.1. Avec HTTPS activé dans ton tailnet, une seule fois sur le PC :

    tailscale serve status                                       # vérifie que le port est libre
    tailscale serve --bg --https=8443 http://127.0.0.1:8790
    tailscale serve --https=8443 off                             # pour l'enlever

Ajoute l'adresse obtenue (`https://mon-pc.exemple.ts.net:8443`) dans `origines`, et dans l'onglet Télé de Zappette pour le bouton « Voir l'écran ».

**N'utilise jamais `tailscale funnel` ni un tunnel public.** La page n'a pas de mot de passe : tout appareil qui l'atteint voit l'écran et commande la télé. Si tu partages ton tailnet, limite l'accès avec ses règles.

## Fonctionnement

- `src/serveur` : `tele.ts` lance scrcpy-server 3.3.3 par le serveur adb du PC, `regie.ts` partage une seule capture entre les pages, `web.ts` sert la page et vérifie Host et Origin.
- `src/page` : décodage WebCodecs. `src/commun` : liste des actions permises, trames, horloge commune du son et de l'image.
- La page ne peut envoyer que les touches prévues et du texte : ni shell, ni fichiers, ni commande adb.
- La capture démarre avec la première page visible et s'arrête 3 s après la dernière. Changer la netteté, ou activer ou couper le son, la relance : environ 1,3 s sans image ni touches, pour toutes les pages ouvertes.
- scrcpy reste en 3.3.3 : c'est la dernière version gérée par la version stable de Tango (`@yume-chan`).
- Le clavier TCL en français relit les touches en AZERTY : `azerty.ts` traduit le texte pour lui. Il ne sait pas écrire `-`, `'`, `_`, `"`, `&` ni les parenthèses ouvrantes (la page le dit), et é, è, à, ç perdent leur signe. Les autres claviers reçoivent le texte tel quel.
- Les vidéos protégées par DRM peuvent sortir en noir. La page l'explique, rien n'est contourné.

## Netteté et délai

Certaines télés n'offrent aux applis aucun encodeur H.264 matériel. C'est le cas de la TCL 75Q7C : elle encode avec son processeur, et trop d'images demandées s'entassent jusqu'à 2,7 s de retard. La régie le détecte et demande moins d'images. Mesuré sur cette télé, accueil en défilement, PC sur le même réseau :

| Netteté | Images/s | Délai médian | 95 % sous |
| --- | --- | --- | --- |
| Rapide, 360p | 24,7 | 43 ms | 86 ms |
| Équilibré, 540p (par défaut) | 14,8 | 70 ms | 154 ms |
| Net, 720p | 8,4 | 102 ms | 155 ms |
| Très net, 1080p | 4,0 | 179 ms | 236 ms |

Délai entre la capture de l'image sur la télé et son dessin dans la page, à 15 ms près, sans compter les dalles de la télé et du PC. Avec un encodeur matériel, les niveaux montent à 1080p60 ; ce cas n'a pas été testé.

## Essayé, pas essayé

- **Essayé sur une TCL 75Q7C :** image, flèches, OK, Retour, Accueil, volume, texte, changement de netteté, trois pages ouvertes à la fois. Le flux du son arrive.
- **Pas vérifié :** le son à l'oreille et s'il reste audible sur la télé, les boutons Marche, Muet et Lecture / pause, les applis protégées par DRM, un vrai téléphone, l'accès hors de la maison.

Tests : `npm test` et `npm run check`.
