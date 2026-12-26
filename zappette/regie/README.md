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
- La capture démarre avec la première page visible et s'arrête 3 s après la dernière. Changer le débit ou activer le son la relance.
- scrcpy reste en 3.3.3 : c'est la dernière version gérée par la version stable de Tango (`@yume-chan`).
- Les vidéos protégées par DRM peuvent sortir en noir. La page l'explique, rien n'est contourné.

Tests : `npm test` et `npm run check`.
