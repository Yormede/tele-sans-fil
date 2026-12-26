# Code tiers

À ce jour, le dépôt ne contient aucun code tiers, sauf le lanceur Gradle de `zappette` (voir plus bas). Le module `ecran-sans-fil/synchro` est écrit pour ce projet et n'utilise que la bibliothèque standard C++.

Tout code repris plus tard sera listé ici avec son auteur, sa licence et son adresse d'origine. Le code sous GPL n'est pas accepté dans ce dépôt, qui est sous licence MIT.

## Zappette

Le dossier `zappette` ne contient aucun de ces composants, sauf le lanceur Gradle. Ils sont téléchargés à la compilation ou au premier lancement. Si tu distribues un APK ou une copie de `regie` avec `node_modules` ou `vendor`, joins le texte de leurs licences.

### Applis Android (inclus dans les APK)

| Composant | Licence |
| --- | --- |
| AndroidX, dont Jetpack Compose, Material 3, Lifecycle, Activity, Core et Media3 (The Android Open Source Project) | Apache-2.0 |
| Kotlin, kotlinx.coroutines et JetBrains annotations (JetBrains) | Apache-2.0 |
| Guava (Google) | Apache-2.0 |
| JSpecify | Apache-2.0 |

### Régie (à l'exécution)

| Composant | Licence |
| --- | --- |
| scrcpy-server 3.3.3, Copyright (C) 2018 Genymobile, Copyright (C) 2018-2025 Romain Vimont | Apache-2.0 |
| Tango : `@yume-chan/adb`, `adb-scrcpy`, `adb-server-node-tcp`, `async`, `event`, `no-data-view`, `scrcpy`, `stream-extra`, `struct`, Copyright (c) 2020-2025 Simon Chan | MIT |
| `ws`, Copyright (c) 2011 Einar Otto Stangvik, 2013 Arnout Kazemier et contributeurs, 2016 Luigi Pinca et contributeurs | MIT |

`@yume-chan/scrcpy` reprend des éléments de scrcpy (Apache-2.0).

### Outils de compilation et de test (non distribués)

| Composant | Licence |
| --- | --- |
| Gradle, dont `gradle/wrapper/gradle-wrapper.jar` et les scripts `gradlew` présents dans ce dépôt | Apache-2.0 |
| TypeScript | Apache-2.0 |
| `@types/node`, `@types/ws`, `undici-types` | MIT |
| JUnit 4 | EPL-1.0 |
| Robolectric | MIT |
| androidtvremote2 0.3.3, utilisé par les scripts de `tools` | Apache-2.0 |

Textes : [Apache-2.0](https://www.apache.org/licenses/LICENSE-2.0), [MIT](https://opensource.org/license/mit), [EPL-1.0](https://www.eclipse.org/legal/epl-v10.html).
