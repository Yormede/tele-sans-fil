# Contribuer

Merci pour ton intérêt pour **Télé sans fil**. C'est un projet indépendant créé par Yormede.

---

## Signaler ta télé

Si tu as une autre Google TV ou Android TV que la TCL 75Q7C, dire ce qui marche ou non est l'aide la plus utile.

Ouvre un ticket avec le modèle **Ma télé** (`.github/ISSUE_TEMPLATE/ma-tele.yml`) en indiquant :
- le modèle exact de ta télé et sa version d'Android / Google TV ;
- les usages et modes testés (Deuxième écran, Copie, Haut-parleur, Rapide, Verrouillés, Film, Zappette, Régie).

Ne colle jamais d'adresse IP ni de nom de réseau Wi-Fi dans un ticket.

---

## Signaler un problème

Ouvre un ticket avec le modèle **Problème** (`.github/ISSUE_TEMPLATE/probleme.yml`) en décrivant :
- les étapes pour reproduire le souci ;
- ta configuration (Windows 11, carte graphique, modèle de télé et version Android) ;
- les extraits utiles de journaux, **sans aucune donnée personnelle** (ni adresse IP, ni nom de réseau, ni nom de machine, ni chemin contenant ton nom d'utilisateur).

Pour une faille de sécurité, **n'ouvre pas de ticket public**. Utilise le rapport de vulnérabilité privé dans l'onglet **Security** de GitHub (voir [docs/securite.md](docs/securite.md)).

---

## Proposer du code

1. Fais un fork du dépôt et crée une branche pour ta modification.
2. Garde des changements ciblés et un code simple.
3. Lance les tests concernés avant de proposer une pull request.

---

## Lancer les tests

### Zappette (Android)

Depuis le dossier `zappette/` (avec `local.properties` configuré, voir [docs/installation.md](docs/installation.md)) :

```sh
./gradlew test
```

Sous Windows :

```bat
gradlew.bat test
```

Pour tester aussi contre l'implémentation de référence Python (`androidtvremote2`), voir [zappette/README.md](zappette/README.md) :

```sh
pip install androidtvremote2==0.3.3 pyopenssl
python tools/fausse_tele.py fausse
ZAPPETTE_FAUSSE_TELE=/chemin/complet/fausse ./gradlew :phone:testDebugUnitTest
```

### Régie (Node.js / TypeScript)

Depuis le dossier `zappette/regie/` (après `npm ci`) :

```sh
npm run check
npm test
```

### Écran sans fil (C++17)

Depuis le dossier `ecran-sans-fil/app/`, avec Visual Studio Build Tools 2022 :

```bat
construire-pc.bat tests\test_synchro.cpp
build\test_synchro.exe

construire-pc.bat tests\test_debit.cpp
build\test_debit.exe

construire-pc.bat tests\test_phase.cpp
build\test_phase.exe

construire-pc.bat tests\test_lien.cpp commun\crypto_win.cpp
build\test_lien.exe

construire-pc.bat tests\test_accueil.cpp commun\crypto_win.cpp
build\test_accueil.exe
```

Pour le module autonome `ecran-sans-fil/synchro/test.cpp` (bibliothèque standard C++17 uniquement), tu peux aussi le compiler avec `cl /std:c++17 /EHsc test.cpp` (ou `c++ -std=c++17 test.cpp -o test`) et exécuter le binaire produit.

---

## Règles du dépôt

- **Licence MIT** : toute contribution doit être compatible avec la [licence MIT](LICENSE).
- **Pas de code GPL** : aucun code sous licence GPL (ou incompatible MIT) n'est accepté.
- **Aucune donnée personnelle** : ne valide ni nom de machine, ni chemin d'utilisateur, ni adresse e-mail, ni adresse IP, ni clé ou mot de passe.
- **Code tiers** : tout fichier ou dépendance repris d'un tiers doit être ajouté dans [THIRD-PARTY.md](THIRD-PARTY.md) avec son auteur, sa licence et son adresse d'origine.
