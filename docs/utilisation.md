# Utilisation

Pour utiliser **Écran sans fil**, le PC et la télé doivent être sur le même réseau local. N'ouvre qu'une seule appli PC à la fois pour une même télé.

---

## Les trois usages d'Écran sans fil

Tu peux choisir l'usage sur le PC ou directement depuis l'accueil de la télé :

- **Deuxième écran** : ajoute un écran virtuel sous Windows et l'affiche sur la télé (jusqu'en 4K à 60 images/s). Nécessite le pilote Parsec Virtual Display. Pendant la diffusion, deux boutons sur le PC permettent de déplacer la dernière fenêtre active vers la télé (**Envoyer cette fenêtre sur la télé**) ou de tout replacer sur le PC (**Tout ramener**).
- **Copie** (`Copie de l'écran`) : duplique l'écran principal du PC sur la télé, sans dépasser la définition de l'écran du PC. Fonctionne sans pilote d'écran virtuel.
- **Haut-parleur** : envoie uniquement le son du PC vers la télé, sans flux vidéo.

### Réglages de l'appli PC

- **Qualité** : `4K, 60 Mbit/s`, `4K légère, 35 Mbit/s`, `1440p, 40 Mbit/s` ou `1080p, 25 Mbit/s`.
- **Décalage image** (modes Verrouillés et Film) : ajustement fin en millisecondes (`-100` à `+100`) si tu observes un léger décalage.
- **Couper le son du PC pendant la diffusion** : rend le PC muet pendant la diffusion et rétablit son son à l'arrêt (même en cas de plantage). Si le PC était déjà muet avant, il le reste.
- **Même niveau que YouTube** : ramène le volume moyen vers `-14 LUFS` (gain entre `-6` et `+12 dB`, limiteur à `-1 dBFS`) sans retard ajouté.

---

## Modes Son et image : lequel choisir ?

| Mode | Retard mesuré (4K, hors dalle) | Comportement | Quand le choisir |
| --- | --- | --- | --- |
| **Rapide** | 49 à 57 ms (vraie vidéo 4K) | Chaque image s'affiche dès son arrivée. Si le son bloque, l'image continue. | Travailler, bouger la souris, naviguer. |
| **Verrouillés** | Environ 160 ms (image de test) | Son et image avancent ensemble sur une horloge commune. Si l'un bloque, l'autre attend, puis les deux repartent ensemble. | Regarder des vidéos courantes. |
| **Film** | Environ 460 ms | Comme Verrouillés, avec une grande réserve fixe choisie au départ et sans baisse automatique de définition. | Regarder un long film sans coupure brève sur Wi-Fi irrégulier. |

---

## Accueil de la télé (Écran sans fil)

Quand l'appli PC est ouverte et associée (même sans diffusion en cours), elle maintient une liaison légère et la télé affiche **PC connecté**.

Avec les flèches de la télécommande :
- En haut, choisis la carte (**Deuxième écran**, **Copie** ou **Haut-parleur**), puis appuie sur **OK** pour lancer immédiatement la diffusion.
- En bas, descends sur la barre de réglages pour changer **Son et image** (**Rapide**, **Verrouillés**, **Film**), **HDR10** (**Oui** / **Non** si ton écran PC en Copie, ton encodeur et ta télé l'acceptent) et **Volume** (`-` / `+` par pas de 5 %).

Les réglages faits sur l'accueil de la télé sont envoyés au PC.

---

## Boutons de la télécommande pendant la diffusion

Pendant une diffusion vidéo, l'interface est dessinée par le PC dans l'image envoyée :

- **OK** : lecture ou pause de la vidéo ouverte sur le PC (navigateur, VLC, etc., via les commandes multimédias Windows).
- **Gauche / Droite** : recule ou avance de 10 secondes dans la vidéo du PC.
- **Haut / Bas** ou **Retour** : ouvre le menu à l'écran (Reprendre, Mode, Son et image, HDR10, Volume du PC, Mesures, Effets [indisponibles pour l'instant], Accueil). Utilise Haut/Bas pour changer de ligne, Gauche/Droite pour modifier une valeur, OK pour valider, Retour pour fermer.
- **Retour deux fois de suite** (en moins de 1,2 s) : arrête la diffusion et met la vidéo du PC en pause.

---

## Volume

Tu peux régler le niveau du flux depuis l'appli PC (curseur **Volume sur la télé**), depuis l'accueil de la télé, ou depuis le menu pendant la diffusion (par pas de 5 %). Les touches de volume de la télécommande règlent directement la télé.

Si tu utilises la régie pendant qu'une version de test d'Écran sans fil portant l'identifiant `.rapide` est ouverte, les boutons de volume de la régie sont désactivés volontairement pour éviter de couper ce chemin audio.

---

## Reconnexion et reprise automatique

- **Coupure réseau** : la télé conserve la dernière image reçue avec un message (« Le PC ne répond plus ») et le PC réessaie indéfiniment. Si tu avais coupé le son du PC, il revient sur le PC après environ 3 secondes sans réponse, puis se recoupe quand la télé revient.
- **Son de la télé perdu** : en mode **Verrouillés**, l'image s'arrête avec le son. Après 5 secondes sans retour, la télé propose de **Continuer sans son** ou d'**Arrêter**.
- **Plantage sur le PC** : si l'appli PC plante en cours de diffusion, un processus de secours la relance automatiquement et reprend la diffusion.

---

## Zappette (téléphone)

> **État d'avancement :** l'application téléphone a été testée contre une télé simulée, mais pas encore essayée sur un vrai téléphone.

Zappette comporte quatre onglets :
- **Envoyer** : colle un lien vidéo, relance un des 30 derniers envois, ou ouvre le navigateur intégré qui repère les flux vidéo non protégés d'une page web. Tu peux aussi utiliser **Partager** puis **Zappette** depuis YouTube, Netflix, Prime Video, Disney+, Crunchyroll, Canal+, TF1+, M6+, france.tv, Arte, Twitch ou ta galerie.
- **Vidéos** : choisit une vidéo stockée sur le téléphone et l'envoie sans perte de qualité vers le lecteur **Zappette TV** via le réseau local.
- **Télécommande** : Marche, Retour, Accueil, croix directionnelle, OK, Recul, Lecture / pause, Avance et volume.
- **Télé** : recherche et association de la télé (code à 6 caractères), et bouton **Voir l'écran** pour ouvrir la régie.

Plus de détails dans [zappette/README.md](../zappette/README.md).

---

## Régie (navigateur)

La régie affiche l'écran de la télé dans Chrome ou Edge (localement ou via Tailscale) et donne une télécommande complète, un champ pour écrire sur la télé, des raccourcis clavier PC et un bouton **Installer** pour en faire une application web.

- **Son** : clique sur **Écouter ici** (demande Android 13 ou plus sur la télé ; certaines applis interdisent la copie de leur son).
- **Netteté** : réglable dans la barre sous l'image. Changer la netteté ou le son relance brièvement la capture pour toutes les pages ouvertes.
- **Vidéos protégées (DRM)** : les applis comme Netflix s'affichent en noir dans la régie (rien n'est contourné). Après 5 secondes de noir, la page affiche des boutons de lecture, le titre et la position quand la télé les fournit, et un lien vers le site officiel.
- **Priorité à Écran sans fil** : dès que l'appli récepteur d'Écran sans fil passe au premier plan sur la télé, la régie coupe automatiquement sa capture, et la reprend quand tu en sors.

Plus de détails dans [zappette/regie/README.md](../zappette/regie/README.md).
