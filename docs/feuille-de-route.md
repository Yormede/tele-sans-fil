# Feuille de route

Le but du projet est de rendre une télé utilisable **entièrement à la voix**, y compris par les personnes malvoyantes ou sans usage des mains. C'est un objectif à atteindre, pas encore un acquis.

## En préparation (pas encore dans ce dépôt)

Les briques ci-dessous sont prévues ou en cours d'écriture et ne sont pas encore publiées dans ce dépôt :

- **Jarvis** : un assistant vocal qui lit l'écran de la télé et s'y déplace comme une personne avec une télécommande. Des crochets d'interface existent déjà dans l'appli PC et l'appli télé, sans l'assistant lui-même.
- **Serveur MCP pour la télé** : pour qu'un assistant IA puisse commander la télé.
- **Voix claires** : pour égaliser le volume des films.
- **Images ajoutées** et **HDR par IA** : prévus comme options dans le menu Effets de l'appli PC.
- **Nouvel accueil et menus en verre** : évolution de l'accueil de la télé et des panneaux.
- **Autres marques de télé** : d'abord d'autres modèles Google TV, avant d'envisager d'autres marques.

## Pistes d'amélioration du code présent

- **Écran sans fil** :
  - Vérifier le HDR10 de bout en bout sur un vrai film HDR.
  - Essayer l'encodage matériel sur puce Intel (Quick Sync via Media Foundation).
  - Tester la reprise après coupure réseau et la perte du son sur une vraie télé.
  - Prévoir une réserve plus grande en mode Film pour absorber les recherches Wi-Fi périodiques de la télé sans pause courte.
- **Zappette et régie** :
  - Essayer l'appli Zappette sur un vrai téléphone Android (et la régie depuis un téléphone et hors de la maison via Tailscale).
  - Vérifier le son de la régie à l'oreille, les boutons Muet et Marche, et d'autres applis protégées.
  - Ajouter la source d'image PC directe dans la régie (`Televiseur.pc`, place prévue dans `zappette/regie/src/serveur/regie.ts`).
