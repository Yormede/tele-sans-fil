# Télé sans fil

**Fais de ta Google TV un deuxième écran et un haut-parleur sans fil pour ton PC, et commande-la depuis ton téléphone.**

[English](README.md) · Français

| ![Écran sans fil](docs/images/ecran-sans-fil.png) | ![Zappette](docs/images/zappette.png) |
| :---: | :---: |
| **Écran sans fil** : ton PC sur la télé | **Zappette** : les vidéos du téléphone sur la télé |

Si ce projet t'est utile, mets-lui une **étoile ⭐**. Elle aide d'autres personnes à le trouver et soutient mon travail.

> **En développement.** Seul le code est publié : il n'y a pas encore d'application prête à télécharger. Essayé sur une seule télé, une TCL 75Q7C sous Google TV (Android 14).

## Ce qui marche aujourd'hui

- **Deuxième écran en 4K à 60 images par seconde**, en Wi-Fi, depuis un PC sous Windows 11. Ou une copie de l'écran, ou la télé en simple haut-parleur.
- **Son et image verrouillés ensemble.** Si l'un bloque, l'autre attend, puis les deux repartent ensemble.
- **Trois modes :** Rapide pour travailler, Verrouillé pour les vidéos, Film pour une image stable avec plus de réserve.
- **Télécommande de la télé :** lecture, pause, saut de 10 secondes, menu, volume.
- **Voir et commander la télé dans le navigateur du PC**, chez toi ou par ton propre réseau Tailscale.

Écrite, mais **pas encore essayée sur un vrai téléphone** : l'appli Zappette, qui envoie les vidéos du téléphone vers la télé, dans l'appli de la télé quand elle existe, et sert de télécommande.

## Quel retard ?

| Mode | Retard | Pour |
| --- | --- | --- |
| Rapide | 49 à 57 ms | Travailler, bouger la souris |
| Verrouillé | environ 160 ms | Les vidéos |
| Film | environ 460 ms | Les longs films |

Mesuré en 4K sur la télé d'essai, avec une vraie vidéo en mode Rapide et une image de test en mode Verrouillé. Retard estimé jusqu'à l'heure d'affichage annoncée par Android, sans compter la dalle.

## Commencer

1. Lis [Installation](docs/installation.md) pour construire les applis.
2. Associe le PC et la télé avec le code à 6 chiffres affiché par la télé.
3. Choisis un mode. [Utilisation](docs/utilisation.md) les explique, avec les boutons de la télécommande.

Il faut Windows 11 sur le PC et Android 11 ou plus sur la télé. Les télés Samsung (Tizen) et LG (webOS) ne sont pas prises en charge.

## Documentation

| Page | Contenu |
| --- | --- |
| [Installation](docs/installation.md) | Outils, construction, première association |
| [Utilisation](docs/utilisation.md) | Modes, télécommande, téléphone |
| [Fonctionnement](docs/architecture.md) | Capture, encodage, réseau, synchronisation du son et de l'image |
| [Sécurité](docs/securite.md) | Chiffrement, association, ce qu'il ne faut jamais exposer |
| [Compatibilité](docs/compatibilite.md) | Ce qui a été essayé ou non |
| [Dépannage](docs/depannage.md) | Image figée, pas de son, télé introuvable |
| [Feuille de route](docs/feuille-de-route.md) | La suite |

## La suite

Le but est une télé que chacun peut utiliser entièrement à la voix, y compris les personnes malvoyantes ou sans usage des mains. Ces parties sont en cours d'écriture et **pas encore dans ce dépôt** :

- **Jarvis**, un assistant vocal qui lit l'écran et s'y déplace comme une personne avec une télécommande.
- **Un serveur MCP**, pour qu'un assistant IA puisse commander la télé.
- **Voix claires**, pour égaliser le volume des films.
- **D'autres marques de télé**, d'abord les autres modèles Google TV.

## Contribuer

Tu as une autre Google TV ? Me dire si ça marche est l'aide la plus utile. Ouvre un [ticket](https://github.com/Yormede/tele-sans-fil/issues) avec le modèle de ta télé, ou lis [CONTRIBUTING.md](CONTRIBUTING.md).

## Crédits et licence

Créé par **[Yormede](https://github.com/Yormede)**. Publié sous [licence MIT](LICENSE) : tu peux utiliser, modifier et partager ce code, à condition de garder la mention de copyright à mon nom.

Les quelques fichiers d'autres auteurs gardent leur licence, listée dans [THIRD-PARTY.md](THIRD-PARTY.md). Projet indépendant, sans lien avec TCL, Google ni les services cités.
