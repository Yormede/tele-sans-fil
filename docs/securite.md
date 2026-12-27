# Sécurité

## Association par code

### Écran sans fil

L'association entre le PC et la télé repose sur un échange de clés ECDH sur la courbe **P-256** avec engagement préalable (`ecran-sans-fil/app/commun/lien.hpp`) :

1. Le PC génère une paire de clés P-256 et un nonce de 32 octets, puis envoie le condensé SHA-256 (`kPair1`) avant de révéler sa clé publique (`kPair3`).
2. La télé et le PC calculent le secret partagé et en dérivent une clé durable (`psk`) et un **code à 6 chiffres** via HMAC-SHA-256.
3. L'association n'est acceptée par la télé que lorsque son écran d'accueil est affiché, une demande à la fois, avec un délai minimal entre deux tentatives. Elle exige à la fois la saisie du code sur le PC et la validation sur la télécommande.
4. La clé durable est enregistrée sur le PC chiffrée par Windows DPAPI (`CryptProtectData` dans `%LOCALAPPDATA%\EcranSansFil\associations`), et sur la télé dans le stockage privé de l'application (`pc-associes`, jusqu'à 8 PC mémorisés).

### Zappette

Zappette utilise le protocole **Android TV Remote v2** sur TLS (ports 6467 pour l'association et 6466 pour les commandes), avec un certificat client RSA 2048 bits auto-signé créé sur le téléphone. Lors de l'association par code à 6 caractères, l'empreinte SHA-256 du certificat de la télé est enregistrée (`PinnedTrust`). Ensuite, tout autre certificat est refusé.

---

## Chiffrement du flux (Écran sans fil)

- À chaque connexion, le PC et la télé s'authentifient par défi-réponse HMAC-SHA-256 (`kHello`, `kChallenge`, `kAuth`).
- Tous les messages suivants (`kSecure`) sont chiffrés et authentifiés en **AES-256-GCM** (BCrypt sous Windows, OpenSSL sous Android), avec deux clés distinctes (« pc vers tele » et « tele vers pc ») et une étiquette d'authentification de 16 octets.
- Un compteur anti-rejeu sur fenêtre glissante de 8192 paquets rejette les doublons, les paquets trop anciens et les paquets modifiés.

---

## Limite au réseau local

- **Écran sans fil** : `isLocal()` (`udp.hpp`) refuse toute adresse IPv4 hors du réseau local : seules passent les plages privées (RFC 1918), les adresses automatiques (lien local) et ce PC lui-même.
- **Port HTTP local du PC** (`local.hpp`) : écoute uniquement sur `127.0.0.1`, exige un jeton aléatoire de 24 octets régénéré à chaque démarrage (`%LOCALAPPDATA%\EcranSansFil\local.json`), vérifie l'en-tête `Host` (`127.0.0.1` ou `localhost`), refuse toute requête venant d'une page web (`Origin` présent) et limite à 40 requêtes par seconde.
- **Serveur de fichiers Zappette** (`FileServer.kt`) : n'accepte que les connexions depuis le réseau local et utilise un chemin aléatoire de 24 octets par partage.
- **Régie** (`web.ts`, `actions.ts`) : le serveur HTTP/WebSocket n'écoute que sur `127.0.0.1`, vérifie `Host` et `Origin` selon `config.json`, et n'accepte qu'une liste fermée de touches et de textes bornés (aucune commande shell ni accès fichier depuis le navigateur).

---

## Journaux

Écran sans fil écrit des journaux locaux de diagnostic des deux côtés (au plus deux fichiers tournants de 2 Mo chacun, sur le PC et dans le dossier externe de l'appli télé).

Ces journaux contiennent uniquement des compteurs, des latences, la force du signal Wi-Fi et la température. Ils ne contiennent ni image, ni son, ni nom de machine, ni adresse IP, et ne sont envoyés nulle part.

---

## Ne jamais exposer adb ni la régie sur internet

- **N'expose jamais `adb` (port 5555) sur internet** : pas de redirection de port sur ta box, pas de tunnel public. Quiconque atteint ce port contrôle entièrement ta télé. Désactive le débogage `adb` sur la télé quand tu ne t'en sers pas.
- **N'expose jamais la régie sur internet** : pas de `tailscale funnel` ni de tunnel public. La page n'a pas de mot de passe : toute personne qui y accède voit l'écran de ta télé et peut la commander.
- Si tu utilises **Tailscale** pour atteindre la régie à distance, utilise `tailscale serve` sur ton tailnet privé et restreins l'accès avec les règles de ton tailnet.

---

## Protocole non audité

Le protocole réseau d'Écran sans fil a été conçu pour ce projet et **n'a pas fait l'objet d'un audit de sécurité**. Même si le code vérifie des vecteurs cryptographiques et le refus de rejeu dans ses tests unitaires (`ecran-sans-fil/app/tests/test_lien.cpp`), utilise-le uniquement sur un réseau local de confiance.

---

## Signaler une faille

Si tu trouves une faille de sécurité, **n'ouvre pas de ticket public**. Utilise le **rapport de vulnérabilité privé** de GitHub dans l'onglet **Security** du dépôt ([ouvrir un rapport](https://github.com/Yormede/tele-sans-fil/security/advisories/new)).
