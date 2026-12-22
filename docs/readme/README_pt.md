# CineRTX

[English](../../README.md) | [简体中文](README_zh.md) | [日本語](README_ja.md) | [한국어](README_ko.md) | [Français](README_fr.md) | [Deutsch](README_de.md) | [Español](README_es.md) | [Português](README_pt.md) | [Русский](README_ru.md) | [Italiano](README_it.md) | [Nederlands](README_nl.md) | [Polski](README_pl.md) | [Türkçe](README_tr.md) | [العربية](README_ar.md) | [हिन्दी](README_hi.md) | [Tiếng Việt](README_vi.md) | [ไทย](README_th.md) | [Bahasa Indonesia](README_id.md)

> Ponto de entrada de engenharia: [SPEC.md](../SPEC.md) é o contrato atual de todo o projeto. Documentos de Phase mais antigos são registros históricos e podem descrever bases já superadas.

> Motor de remasterização de vídeo e NLE de nova geração, 100 % GPU, para NVIDIA RTX (`v0.5.0`). Pipeline de hardware zero-copy que integra NVDEC, RTX Video Super Resolution (VSR), o mapeamento de tons inverso TrueHDR, a interpolação de quadros real de dupla via (fluxo óptico NVOFA + inferência de aprendizado profundo TensorRT RIFE) e a codificação de hardware AV1/HEVC 10-bit da NVENC — entregue por três estações de trabalho isomórficas (Win32 nativa / WebUI / CLI headless), orientadas por um único contrato de parâmetros SSOT.

---

## Destaques (arquitetura `v0.5.0` Phase 13)

- **Base da linguagem C++23**: o CMake solicita cxx_std_23; o preset atual do MSVC usa /std:c++latest. As auditorias do CMake impõem no máximo 35 tipos nomeados justificados e no máximo 23,000 SLOC puros do Core Engine; o checkout atual precisa ser auditado novamente antes de relatar contagens medidas.
- **Pegada mínima de DLLs do sistema importadas estaticamente em um único EXE**:
  - **Executável unificado (`CineRTX.exe`)**: estritamente **2 DLLs físicas do sistema** (`kernel32.dll`, `ws2_32.dll`) + 1 API Set de sincronização da STL do MSVC (`api-ms-win-core-synch-l1-2-0.dll`) — zero importações estáticas de `user32.dll`, `gdi32.dll`, `d3d12.dll`, `dxgi.dll`, `bcrypt.dll` ou `advapi32.dll`.
  - Todas as APIs de GUI/D3D12/Áudio/NVOF/NGX são carregadas sob demanda via `LoadLibraryExW(..., LOAD_LIBRARY_SEARCH_SYSTEM32)`; as invocações CLI com `--headless` carregam zero DLLs de GUI.
- **Pipeline zero-copy 100 % GPU**: os quadros de vídeo residem 100 % na memória do dispositivo GPU desde a decodificação (`NVDEC`), passam pela interoperabilidade zero-copy D3D12/CUDA para o RTX Video SDK (`VSR` + `TrueHDR`), pelo empacotamento P010 fundido em CUDA, até a codificação de hardware (`NVENC`), com zero leitura de volta da pré-visualização (`D2H == 0 B`) via DirectComposition.
- **Interpolação de quadros real de dupla via**: a rota A usa o fluxo óptico de hardware NVOFA nativo do driver com compensação de movimento PTX; a rota B usa inferência de aprendizado profundo com TensorRT 10.13.3.9 + RIFE v4.25. Ambas residem no plugin isolado `rtx_ngx_bridge.dll` e compartilham um único contexto CUDA `D3D12Interop`, com desvio de duplicatas em cortes bruscos de cena.
- **Codificação de hardware AV1 10-bit por padrão**: codificação AV1 10-bit HDR10 moderna por padrão em NVIDIA Ada Lovelace / Blackwell (>= sm_89), com fallback automático e suave para HEVC Main10 em arquiteturas RTX anteriores.
- **Esquema de parâmetros compartilhado**: um único kParamDescriptors governa Win32, WebUI e CLI com campos, valores padrão, intervalos e flags de comando compartilhados.
- **Estação de trabalho profissional Win32 "3+1" de quatro estados**: interface nativa em NVIDIA Signature Green (`#76B900`) com a matriz de transcodificação `[1] Encoder`, a reprodução de revisão `[2] Player`, a linha do tempo de quatro faixas `[3] NLE` na base temporal **706,305,600,000 Hz Flicks**, exata para NTSC e sem perdas, e a quarta forma `+1` (associação de arquivos de vídeo para abertura por duplo clique na reprodução rápida VSR dinâmica em tela cheia sem bordas).
- **Alternância de idioma bilíngue**: o Win32 alterna entre inglês e chinês com Ctrl+L.
- **Executável único autossuficiente e registro em DebugView**: FFmpeg estático podado com precisão cirúrgica (filtros de bitstream `libavformat`/`libavcodec`) vinculado estaticamente; os diagnósticos ao vivo fluem via `OutputDebugStringW` (`[CineRTX]`), sem arquivos de log em disco.

---

## Início rápido

### 1. Estação de trabalho nativa Win32 "3+1" (Windows)

Execute `CineRTX.exe` sem argumentos para abrir a estação nativa de quatro estados:
```powershell
./CineRTX.exe
```
- `[1] Encoder`: matriz de transcodificação SSOT de 20 parâmetros com arrastar e soltar.
- `[2] Player`: reprodução de revisão; `[3] NLE`: edição de quatro faixas na linha do tempo Flicks.
- `+1` quarta forma: associe arquivos de vídeo ao `CineRTX.exe` e clique duas vezes para abrir a reprodução rápida VSR dinâmica em tela cheia sem bordas.
- **Troca de idioma instantânea**: pressione `Ctrl+L` para alternar entre inglês e chinês no local.

### 2. Estação de trabalho WebUI v3 no navegador (Encoder / Player / NLE)
```powershell
CineRTX.exe --webui --webui-port 8787 --webui-state webui/state.json
```
A ponte JSON sem dependências conversa com `CineRTX.exe` via `--schema-json` e `--session-stdio` — mesmos parâmetros, mesmos estados.

### 3. Interface de linha de comando (CLI unificada de um único EXE)
Use `CineRTX.exe` com `--headless` ou com argumentos de transcodificação (carrega zero DLLs de GUI no modo headless):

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

### 4. Diagnósticos ao vivo com o DebugView
Inicie o Sysinternals DebugView, habilite "Capture Win32 + Global Win32" e filtre `[CineRTX]` — todos os eventos de decodificação/codificação/sondagem fluem lá em tempo real, em ambos os idiomas da interface.

---

## Compilação a partir do código-fonte

### Requisitos
- **SO**: Windows 10/11 de 64 bits
- **Compilador**: Visual Studio 2026 / 2022 (MSVC 19.51+; o preset atual do Windows usa /std:c++latest, /W4 /WX e /arch:AVX2, enquanto o CMake solicita o nível de recurso da linguagem C++23), ou o toolchain Zig 0.13 incluído
- **Sistema de compilação**: CMake 3.25+ e Ninja
- **Hardware**: NVIDIA GeForce RTX Séries 30 / 40 / 50 ou GPU profissional RTX
- **Driver**: NVIDIA Game Ready / Studio Driver 550.00+ (621.24+ WHQL recomendado para a Série RTX 50)

### Etapas de compilação e auditoria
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

Os binários ficam em `.vs/build/cmake/<preset>/` (consulte `CMakePresets.json`).

---

## Empacotamento de versão portátil

Para criar um pacote de versão limpo e independente (~34 MB):
```powershell
cmake -DBUILD_DIR=.vs/build/cmake/windows-msvc-ninja -P cmake/PackageRelease.cmake
```
Gera `.vs/build/dist/CineRTX-v0.5.0-windows-x64.zip` acompanhado de manifestos SHA-256 e instruções.

---

## Visão geral da arquitetura

```
 [ Contêiner de vídeo de entrada (MP4/MKV) ]
                |
                v  (Desmultiplexador FFmpeg estático)
 [ Pacotes de bitstream comprimido ] -----> [ Cópia do fluxo de áudio ]
                |                                     |
                v                                     |
 [ Decodificador NVDEC ] (cuvidMapVideoFrame64)       |
                |                                     |
                v  (Memória do dispositivo NV12)      |
 [ Interpolação real de dupla via ]                   |
   (fluxo óptico NVOFA | TensorRT RIFE)               |
                |                                     |
                v                                     |
 [ Interoperabilidade zero-copy D3D12 / CUDA ]        |
                |                                     |
                v                                     |
 [ RTX Video VSR + TrueHDR ] (ponte NGX)              |
                |                                     |
                v  (Superfície RGBA16F)               |
 [ Kernel CUDA de empacotamento P010 fundido ]        |
                |                                     |
                v  (P010 10-bit BT.2020 / PQ)         |
 [ Codificador de hardware NVENC ]                    |
   (AV1 10-bit / HEVC Main10)                         |
                |                                     |
                v                                     v
 [ Multiplexador FFmpeg estático (av1C / HVCC Extradata + passagem de áudio) ]
                |
                v
 [ Saída remasterizada 4K HDR10 (MP4/MKV) ]
```

---

## Licenciamento e conformidade com código aberto

- O código do motor principal é licenciado sob **GPL-3.0-or-later WITH Plugin-Exception** (veja [LICENSE](../../LICENSE) e [COPYING.EXCEPTION](../../COPYING.EXCEPTION)).
- Os componentes proprietários do SDK da NVIDIA (`rtx_ngx_bridge.dll`, `nvngx_vsr.dll`, `nvngx_truehdr.dll`) executam-se por trás de limites dinâmicos rigorosos regidos pela Plugin-Exception.
