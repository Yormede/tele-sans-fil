# Télé sans fil

Se servir d'une télé Google TV comme deuxième écran sans fil d'un PC, et comme haut-parleur du PC, avec le son et l'image verrouillés ensemble.

> **En développement.** Aucune application prête à installer n'est encore publiée, seulement le code. L'écran sans fil fonctionne entre un PC sous Windows 11 et une télé Google TV ; il n'a été essayé que sur une seule télé.

## Où en est le projet

| Partie | État |
| --- | --- |
| `ecran-sans-fil/synchro` : verrouillage du son et de l'image | Écrit, 28 tests simulés réussis sur PC. Jamais exécuté sur une télé. |
| `ecran-sans-fil/app` : application Windows et application Google TV | Code en ligne. Essayée entre un PC et une vraie télé, en 3840x2160 à 60 images/s. Mesures et limites dans son [README](ecran-sans-fil/app/README.md). |
| Moteur vidéo à très faible latence | À l'étude, pas encore en ligne |
| [`zappette`](zappette/) : envoyer des vidéos à la télé, la voir et la contrôler depuis le téléphone | Code en ligne, à compiler soi-même. Détail des essais dans son README. |

## Le principe du verrouillage

Le son et l'image portent l'heure de leur capture, donnée par la même horloge du PC. La télé affiche chaque image quand le son de cet instant est entendu. Si l'un des deux manque, les deux s'arrêtent, puis repartent ensemble.

Un mode rapide affiche au contraire chaque image dès son arrivée, sans attendre le son.

## Lancer les tests

Avec un compilateur C++17 :

```sh
cd ecran-sans-fil/synchro
g++ -std=c++17 -O2 -o tests test.cpp && ./tests
```

## Construire l'application

Voir [ecran-sans-fil/app](ecran-sans-fil/app/README.md).

## Matériel visé

Le projet est développé avec une télé TCL sous Google TV. Il devrait pouvoir servir sur d'autres télés Google TV, mais rien n'est vérifié. Projet indépendant, sans lien avec TCL ni Google ; les noms cités appartiennent à leurs propriétaires.

## Licence

[MIT](LICENSE). Voir aussi [THIRD-PARTY.md](THIRD-PARTY.md).

## In English

Use a Google TV as a wireless second screen and speaker for a PC, with audio and video locked to one clock: if either stalls, both pause and resume together. **Work in progress:** source code only, no ready-made download yet. The repository holds the Windows sender and the Google TV receiver (`ecran-sans-fil/app`), tested between a Windows 11 PC and a single Google TV set, the C++17 synchronisation module (`ecran-sans-fil/synchro`), and Zappette (`zappette`), a phone app, TV player and web page to view and control the TV. Independent project, not affiliated with TCL or Google.
