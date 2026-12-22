# CineRTX

[English](../../README.md) | [简体中文](README_zh.md) | [日本語](README_ja.md) | [한국어](README_ko.md) | [Français](README_fr.md) | [Deutsch](README_de.md) | [Español](README_es.md) | [Português](README_pt.md) | [Русский](README_ru.md) | [Italiano](README_it.md) | [Nederlands](README_nl.md) | [Polski](README_pl.md) | [Türkçe](README_tr.md) | [العربية](README_ar.md) | [हिन्दी](README_hi.md) | [Tiếng Việt](README_vi.md) | [ไทย](README_th.md) | [Bahasa Indonesia](README_id.md)

> Point d'entrée pour les ingénieurs : [SPEC.md](../SPEC.md) est le contrat actuel à l'échelle du projet. Les anciens documents Phase sont des archives historiques et peuvent décrire des bases de référence désormais dépassées.

> Moteur de remasterisation vidéo et de montage NLE de nouvelle génération, entièrement sur GPU, pour NVIDIA RTX (`v0.5.0`). Un pipeline matériel zéro copie intégrant NVDEC, la super-résolution RTX Video (VSR), la cartographie de tons inverse TrueHDR, l'interpolation d'images réelle à double chemin (flux optique NVOFA + TensorRT RIFE) et l'encodage matériel AV1/HEVC 10-bit NVENC — proposé via trois postes de travail isomorphes (Win32 natif / WebUI / CLI headless) pilotés par un contrat de paramètres SSOT unique.

---

## Points forts (architecture Phase 13 `v0.5.0`)

- **Base linguistique C++23** : CMake demande cxx_std_23 ; le preset MSVC actuel utilise /std:c++latest. Les audits CMake imposent au maximum 35 types nommés justifiés et 23,000 SLOC Pure pour le Core Engine ; la version courante doit être ré-auditée avant de rapporter des mesures.
- **Empreinte minimale d'imports DLL système statiques pour un EXE unique** :
  - **Exécutable unifié (`CineRTX.exe`)** : strictement **2 DLL système physiques** (`kernel32.dll`, `ws2_32.dll`) + 1 API Set de synchronisation STL MSVC (`api-ms-win-core-synch-l1-2-0.dll`) — aucun import statique de `user32.dll`, `gdi32.dll`, `d3d12.dll`, `dxgi.dll`, `bcrypt.dll` ni `advapi32.dll`.
  - Toutes les API GUI/D3D12/Audio/NVOF/NGX sont chargées à la demande via `LoadLibraryExW(..., LOAD_LIBRARY_SEARCH_SYSTEM32)` ; les invocations CLI `--headless` ne chargent aucune DLL GUI.
- **Pipeline zéro copie entièrement GPU** : les images vidéo résident à 100 % dans la mémoire du périphérique GPU, du décodage (`NVDEC`) à l'interopérabilité zéro copie D3D12/CUDA pour RTX Video SDK (`VSR` + `TrueHDR`), en passant par le compactage CUDA fusionné P010, jusqu'à l'encodage matériel (`NVENC`), avec zéro lecture de retour pour l'aperçu (`D2H == 0 B`) via DirectComposition.
- **Interpolation d'images réelle à double chemin** : la route A utilise le flux optique matériel NVOFA natif du pilote avec compensation de mouvement PTX ; la route B utilise l'inférence deep learning TensorRT 10.13.3.9 + RIFE v4.25. Les deux résident dans le plugin isolé `rtx_ngx_bridge.dll` et partagent un seul contexte CUDA `D3D12Interop`, avec contournement des doublons sur coupure de scène difficile.
- **Encodage matériel AV1 10-bit par défaut** : encodage AV1 10-bit HDR10 moderne par défaut sur NVIDIA Ada Lovelace / Blackwell (>= sm_89), avec repli automatique et transparent vers HEVC Main10 sur les architectures RTX plus anciennes.
- **Schéma de paramètres partagé** : un seul kParamDescriptors pilote Win32, WebUI et CLI avec des champs, valeurs par défaut, plages et indicateurs de commande partagés.
- **Poste de travail professionnel Win32 « 3+1 » à quatre états** : interface native NVIDIA Signature Green (`#76B900`), matrice de transcodage `[1] Encoder`, lecture de contrôle `[2] Player`, chronologie à quatre pistes `[3] NLE` sur la base temporelle **706,305,600,000 Hz Flicks** sans reste ni perte, exacte pour NTSC, et la quatrième forme `+1` (associer les fichiers vidéo à `CineRTX.exe` et double-cliquer pour une lecture rapide VSR dynamique en plein écran sans bordure).
- **Bascule bilingue** : Win32 bascule entre l'anglais et le chinois avec Ctrl+L.
- **Exécutable unique autonome et journalisation DebugView** : FFmpeg statique taillé au scalpel (filtres de flux de bits `libavformat`/`libavcodec`) lié statiquement ; les diagnostics en direct sont diffusés via `OutputDebugStringW` (`[CineRTX]`) sans aucun fichier journal sur disque.

---

## Démarrage rapide

### 1. Poste de travail natif Win32 « 3+1 » (Windows)

Exécutez `CineRTX.exe` sans arguments pour lancer le poste de travail natif à quatre états :
```powershell
./CineRTX.exe
```
- `[1] Encoder` : matrice de transcodage SSOT à 20 paramètres avec glisser-déposer.
- `[2] Player` : lecture de contrôle ; `[3] NLE` : montage à quatre pistes sur la chronologie Flicks.
- `+1` quatrième forme : associez les fichiers vidéo à `CineRTX.exe` et double-cliquez pour ouvrir la lecture rapide VSR dynamique en plein écran sans bordure.
- **Bascule linguistique à chaud** : appuyez sur `Ctrl+L` pour passer de l'anglais au chinois sur place.

### 2. Poste de travail navigateur WebUI v3 (Encoder / Player / NLE)
```powershell
CineRTX.exe --webui --webui-port 8787 --webui-state webui/state.json
```
Le pont JSON sans dépendance communique avec `CineRTX.exe` via `--schema-json` et `--session-stdio` — paramètres identiques, états identiques.

### 3. Interface en ligne de commande (CLI unifiée à EXE unique)
Utilisez `CineRTX.exe` avec `--headless` ou des arguments de transcodage (aucune DLL GUI chargée en mode headless) :

```powershell
# 1. Print version (0.5.0) and export 20-parameter SSOT schema JSON
./CineRTX.exe --version
./CineRTX.exe --headless --schema-json

# 2. Hardware probe and environment diagnostics
./CineRTX.exe --headless --probe

# 3. Default out-of-the-box 4K 60fps HDR10 remaster
# (AV1 10-bit + NVOFA optical flow + VSR 4 + TrueHDR 1000 nits)
./CineRTX.exe --input in.mp4 --output out_4k60_hdr10.mp4

# 4. Custom HDR peak luminance (1500 nits) and VSR tier
./CineRTX.exe --input in.mp4 --output out.mp4 --peak-nits 1500 --vsr-quality 4

# 5. TensorRT RIFE v4.25 deep-learning master interpolation
./CineRTX.exe --input in.mp4 --output out_rife.mp4 --rife-engine models/rife_v4.25_wide.engine

# 6. View full CLI options
./CineRTX.exe --help
```

### 4. Diagnostics en direct avec DebugView
Lancez Sysinternals DebugView, activez « Capture Win32 + Global Win32 » et filtrez `[CineRTX]` — tous les événements de décodage/encodage/sondage y sont diffusés en temps réel, dans les deux langues de l'interface.

---

## Compilation depuis les sources

### Prérequis
- **Système d'exploitation** : Windows 10/11 64-bit
- **Compilateur** : Visual Studio 2026 / 2022 (MSVC 19.51+ ; le preset Windows actuel utilise /std:c++latest, /W4 /WX et /arch:AVX2 tandis que CMake demande le niveau de fonctionnalité C++23), ou la chaîne d'outils Zig 0.13 fournie
- **Système de build** : CMake 3.25+ et Ninja
- **Matériel** : NVIDIA GeForce RTX 30 / 40 / 50 Series ou GPU RTX Professional
- **Pilote** : NVIDIA Game Ready / Studio Driver 550.00+ (621.24+ WHQL recommandé pour RTX 50 Series)

### Étapes de compilation et d'audit
```powershell
# 1. Configure (MSVC preset; on machines without VS use the zig-windows preset)
cmake --preset windows-msvc-ninja

# 2. Compile targets (CineRTX.exe, rtx_ngx_bridge.dll, rtx_tests.exe)
cmake --build --preset windows-msvc-ninja

# 3. Run full unit test suite (199 tests)
./.vs/build/cmake/windows-msvc-ninja/rtx_tests.exe

# 4. Run Phase 13 native CMake hard audit gates (or simply run .\build.bat)
cmake -P cmake/AuditTypes.cmake
cmake -P cmake/AuditSloc.cmake
cmake -P cmake/AuditSpdx.cmake
cmake -P cmake/AuditPrivacy.cmake
cmake -P cmake/ContractGuard.cmake
cmake -DTARGET_BIN=.vs/build/cmake/windows-msvc-ninja/CineRTX.exe -P cmake/AuditImports.cmake
```

Les binaires sont déposés sous `.vs/build/cmake/<preset>/` (voir `CMakePresets.json`).

---

## Packaging d'une version portable

Pour créer un paquet de version propre et autonome (~34 MB) :
```powershell
cmake -DBUILD_DIR=.vs/build/cmake/windows-msvc-ninja -P cmake/PackageRelease.cmake
```
Génère `.vs/build/dist/CineRTX-v0.5.0-windows-x64.zip` accompagné de manifestes SHA-256 et d'instructions.

---

## Vue d'ensemble de l'architecture

```
 [ Conteneur vidéo d'entrée (MP4/MKV) ]
                |
                v  (Démultiplexeur FFmpeg statique)
 [ Paquets de bits compressés ] --------> [ Copie du flux audio ]
                |                                     |
                v                                     |
 [ Décodeur NVDEC ] (cuvidMapVideoFrame64)            |
                |                                     |
                v  (NV12 en mémoire de périphérique)  |
 [ Interpolation réelle à double chemin ]             |
   (NVOFA flux optique | TensorRT RIFE)               |
                |                                     |
                v                                     |
 [ Interopérabilité zéro copie D3D12 / CUDA ]         |
                |                                     |
                v                                     |
 [ RTX Video VSR + TrueHDR ] (pont NGX)               |
                |                                     |
                v  (Surface RGBA16F)                  |
 [ Noyau de compactage CUDA P010 fusionné ]           |
                |                                     |
                v  (P010 10-bit BT.2020 / PQ)         |
 [ Encodeur matériel NVENC ]                          |
   (AV1 10-bit / HEVC Main10)                         |
                |                                     |
                v                                     v
 [ Muxeur FFmpeg statique (Extradata av1C / HVCC + passage audio) ]
                |
                v
 [ Sortie 4K HDR10 remasterisée (MP4/MKV) ]
```

---

## Licences et conformité open source

- Le code du moteur principal est sous licence **GPL-3.0-or-later WITH Plugin-Exception** (voir [LICENSE](../../LICENSE) et [COPYING.EXCEPTION](../../COPYING.EXCEPTION)).
- Les composants SDK propriétaires NVIDIA (`rtx_ngx_bridge.dll`, `nvngx_vsr.dll`, `nvngx_truehdr.dll`) s'exécutent derrière des frontières dynamiques strictes régies par le Plugin-Exception.
