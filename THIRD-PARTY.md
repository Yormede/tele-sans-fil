# Code tiers

Le dépôt ne contient pas de bibliothèque tierce, sauf le lanceur Gradle de `zappette` et les en-têtes NVENC et AMF de `ecran-sans-fil` (voir plus bas). Le module `ecran-sans-fil/synchro` n'utilise que la bibliothèque standard C++.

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

## Écran sans fil (`ecran-sans-fil/app`)

- **OpenSSL** (Apache-2.0) : lié à l'application Google TV à la compilation, non inclus ici.
- **nvEncodeAPI.h**, Copyright (c) 2010-2026 NVIDIA Corporation (MIT, texte en tête du fichier) : `pc/tiers/nvEncodeAPI.h`, pris dans https://github.com/FFmpeg/nv-codec-headers. La bibliothèque NVENC elle-même vient du pilote de la carte.
- Polices : aucune n'est incluse. L'appli PC utilise celles de Windows et l'appli Google TV celles de la télé.
- **AMF**, Copyright (c) 2018 Advanced Micro Devices, Inc. (MIT, texte en tête des fichiers) : `pc/tiers/amf`, en-têtes pris dans https://github.com/GPUOpen-LibrariesAndSDKs/AMF. La bibliothèque AMF elle-même vient du pilote de la carte.
- **Parsec Virtual Display Driver** : pilote de Parsec, à installer à part, non inclus ni redistribué. Sans lui, seuls les modes Copie et Haut-parleur fonctionnent.
- **parsec-vdd**, https://github.com/nomi-san/parsec-vdd : `pc/ecran_virtuel.hpp` reprend l'interface du pilote décrite par ce projet, sous la licence suivante.

```text
Copyright (c) 2023, Nguyen Duy All rights reserved.
GitHub repo: https://github.com/nomi-san/parsec-vdd/

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

  * Redistributions of source code must retain the above copyright notice,
    this list of conditions and the following disclaimer.
  * Redistributions in binary form must reproduce the above copyright
    notice, this list of conditions and the following disclaimer in the
    documentation and/or other materials provided with the distribution.

THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE
POSSIBILITY OF SUCH DAMAGE.
```
