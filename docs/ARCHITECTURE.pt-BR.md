# Ipotyva — Plano e Arquitetura (Video Wallpaper para Windows)

> Documento vivo. Decisões de arquitetura relevantes devem virar ADRs em `docs/adr/`.

## 1. Objetivos e restrições

| Item | Meta |
|---|---|
| Linguagem | C++20 (MSVC, `/std:c++20 /permissive-`) |
| APIs | **Apenas o Windows SDK**: Win32, COM, Direct3D 11/DXGI, Media Foundation, Shell, WTS, Power. Zero bibliotecas de terceiros. |
| Runtime | CRT estática (`/MT`) → um único `.exe`, sem redistribuíveis |
| CPU (1080p H.264 em loop) | < 1% em hardware moderno; **0%** quando pausado |
| RAM | < 40 MB working set (alvo < 25 MB) |
| Binário | < 500 KB |
| Arquiteturas | **x64** e **ARM64** (o Windows 11 **26H1** é exclusivo para ARM64/Snapdragon X2) |
| SOs | Compila para Win10 1903+ (`NTDDI_WIN10_19H1`); suporte oficial: Windows 10 21H2/22H2 (incl. LTSC 2021), Windows 11 23H2, 24H2 (incl. LTSC 2024), 25H2, 26H1, 26H2 |

> [!IMPORTANT]
> "Somente Win32" aqui significa **somente o que vem no Windows**. Decodificar vídeo exige o **Media Foundation** e renderizar com eficiência exige **Direct3D 11**; ambos fazem parte do SO e do SDK. Sem eles você teria que escrever um decoder H.264 próprio, o que vai contra a meta de desempenho.

## 2. Visão geral da arquitetura

```mermaid
flowchart TD
    subgraph Proc["Ipotyva.exe (processo único, mutex nomeado)"]
        App["App / Message Loop<br/>(thread de UI)"]
        Tray["TrayIcon<br/>(Shell_NotifyIcon)"]
        Cfg["Config<br/>(INI em %LOCALAPPDATA%)"]
        Policy["PlaybackPolicy<br/>(fullscreen, bateria, lock, display off)"]
        Desk["DesktopHost<br/>(Progman / WorkerW)"]
        Mon["MonitorManager<br/>(EnumDisplayMonitors, DPI v2)"]
        Rend["Renderer<br/>(D3D11 + DXGI flip model)"]
        Media["VideoSource<br/>(IMFMediaEngine, DXVA)"]
        Diag["Diagnostics<br/>(log + MiniDump)"]
    end
    Explorer["explorer.exe"] -->|"TaskbarCreated / crash"| App
    App --> Tray & Cfg & Policy & Desk & Mon
    Mon --> Rend
    Desk -->|"HWND pai"| Rend
    Media -->|"frames na GPU"| Rend
    Policy -->|"play / pause"| Media
```

### Modelo de threads
- **Thread de UI (principal):** message loop, bandeja, eventos do sistema e da política. Nunca bloqueia.
- **Thread de renderização (uma):** espera pelo frame (`OnVideoStreamTick` + waitable swap chain / `MsgWaitForMultipleObjects`), transfere o frame para cada swap chain e chama `Present`. Quando pausada, bloqueia em um evento, sem consumir CPU.
- O Media Foundation usa threads internas próprias (work queues), mas a decodificação fica na GPU via DXVA.
- A comunicação entre threads usa `PostMessage` e eventos/`std::atomic`. Não há locks no caminho crítico do frame.

## 3. Módulos

| Módulo | Responsabilidade | APIs principais |
|---|---|---|
| `core/App` | Ciclo de vida, single-instance, message loop, roteamento de eventos | `CreateMutexW`, `RegisterWindowMessageW("TaskbarCreated")` |
| `desktop/DesktopHost` | Encontrar e parentar no WorkerW; detectar o layout clássico e o do 24H2+; reanexar quando o Explorer reinicia | `SendMessageTimeoutW(Progman, 0x052C)`, `EnumWindows`, `FindWindowExW`, `SetParent` |
| `display/MonitorManager` | Enumerar monitores, retângulos no virtual screen, DPI, hotplug | `EnumDisplayMonitors`, `GetMonitorInfoW`, `WM_DISPLAYCHANGE`, `WM_DPICHANGED` |
| `render/Renderer` | Dispositivo D3D11, uma swap chain flip-model por monitor, scaling (fill/fit/stretch/center), recuperação de device-lost | `D3D11CreateDevice`, `IDXGIFactory2::CreateSwapChainForHwnd`, `DXGI_SWAP_EFFECT_FLIP_DISCARD` |
| `media/VideoSource` | Abrir o arquivo, loop, play/pause, mudo, decodificação por hardware em modo *frame server* | `IMFMediaEngineEx`, `IMFDXGIDeviceManager`, `TransferVideoFrame` |
| `policy/PlaybackPolicy` | Decidir quando pausar: app em fullscreen, bateria, economia de energia, sessão bloqueada, monitor desligado, RDP, wallpaper encoberto | `SHQueryUserNotificationState`, `RegisterPowerSettingNotification`, `WTSRegisterSessionNotification`, `SetWinEventHook(EVENT_SYSTEM_FOREGROUND)` |
| `ui/TrayIcon` | Menu (abrir vídeo, pausar, configurações, sair) e recriação após o Explorer reiniciar | `Shell_NotifyIconW`, `TrackPopupMenuEx`, `IFileOpenDialog` |
| `ui/SettingsWindow` | Janela única de configurações (Claro/Escuro/Mica, DPI PerMonitorV2, miniatura estática) | `DwmSetWindowAttribute`, `SetWindowTheme`, `IFileOpenDialog` |
| `i18n/Strings` | Tabela localizada `pt-BR` e `en-US` com detecção automática do idioma do Windows | `GetUserDefaultUILanguage` |
| `config/Config` | Leitura/escrita de INI UTF-8 com parser próprio e escrita atômica | `ReplaceFileW` / `MoveFileExW(MOVEFILE_REPLACE_EXISTING)` |
| `sys/Autostart` | Entrada em `HKCU\...\Run` | `RegSetKeyValueW` |
| `diag/Diagnostics` | Log em anel (arquivo pequeno com rotação), crash dump e handler de SEH | `SetUnhandledExceptionFilter`, `MiniDumpWriteDump` |
| `util/*` | RAII para HANDLE/HWND/COM (`ComPtr` via `<wrl/client.h>`), `Result<T>`, conversão UTF-8/16 | — |

## 4. Pontos críticos de compatibilidade

### 4.1 Anexar ao desktop (WorkerW), o ponto mais frágil
- **Layout clássico (Win10 até Win11 23H2):** enviar `0x052C` ao `Progman`. O Explorer cria um `WorkerW` irmão, posicionado atrás do `WorkerW` que contém o `SHELLDLL_DefView`. A janela é parentada nesse WorkerW vazio.
- **Layout 24H2+ (inclui 25H2/26H1/26H2 e LTSC 2024):** o `SHELLDLL_DefView` passou a ser filho direto do `Progman`, e o WorkerW de wallpaper virou **filho do Progman**, abaixo do DefView. A janela é parentada nesse WorkerW (ou no Progman, com Z-order abaixo do DefView).
- **Estratégia:** detectar a topologia em tempo de execução, sem depender do número de build. Usar o build apenas como dica no log.
- **Robustez:** tratar `TaskbarCreated` (Explorer reiniciou), validar periodicamente com `IsWindow(parent)` e fazer re-attach com backoff. Usar `SendMessageTimeoutW` para nunca travar caso o Explorer esteja pendurado.

> [!WARNING]
> Esse mecanismo não é documentado pela Microsoft e pode mudar em qualquer feature update. Por isso ele fica isolado em `DesktopHost`, com testes manuais obrigatórios por versão (matriz na seção 8) e um modo de *fallback*: janela `WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW` posicionada em `HWND_BOTTOM`.

### 4.2 Codecs por edição
| Edição | Situação |
|---|---|
| Home/Pro | H.264 nativo. HEVC/AV1/VP9 dependem de extensões da Store |
| **LTSC / IoT** | Sem Store. **H.264 é a única aposta segura**; HEVC normalmente não está disponível |
| **Edições N / KN** | **Não têm Media Foundation.** Detectar (`MFStartup` falha ou `mfplat.dll` ausente) e mostrar mensagem pedindo o *Media Feature Pack* |

→ Formato oficial recomendado: **MP4 (H.264, perfil High, sem áudio)**. Os demais formatos funcionam "se o SO suportar", e o erro é informado com clareza ao usuário.

### 4.3 DPI e multimonitor
- Manifesto com `PerMonitorV2`, `longPathAware`, `activeCodePage=UTF-8` e `supportedOS` para Win10/11.
- O WorkerW cobre o *virtual screen*. As coordenadas são ajustadas por `GetSystemMetrics(SM_XVIRTUALSCREEN/SM_YVIRTUALSCREEN)` (monitores à esquerda/acima do principal têm coordenadas negativas).
- Com o mesmo vídeo em N monitores, ele é **decodificado uma vez** e apresentado em N swap chains.

## 5. Desempenho ("ultra rápido")
1. **Pipeline inteiro na GPU:** decode DXVA → textura NV12 → `TransferVideoFrame` (conversão/scaling pelo video processor) → backbuffer. Nenhum frame passa pela CPU.
2. **Flip model** (`FLIP_DISCARD`) + `DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT`, que permite overlay/independent flip quando o DWM permite.
3. **Apresentar só quando há frame novo.** Um vídeo de 30 fps gera 30 `Present`/s, não 144.
4. **Pausa real:** `Pause()` no engine e a thread de render bloqueada em evento → 0% de CPU/GPU.
5. **EcoQoS:** `SetProcessInformation(ProcessPowerThrottling)` + `PROCESS_MODE_BACKGROUND_BEGIN` opcional, memória com prioridade baixa (`MEMORY_PRIORITY_LOW`).
6. Sem timers de alta resolução (`timeBeginPeriod` proibido), sem polling: tudo baseado em eventos do SO.
7. Build: `/O2 /GL /LTCG /Gy /OPT:REF /OPT:ICF`, sem RTTI (`/GR-`). Exceções C++ apenas nas bordas, ou desligadas com `Result<T>`.
8. **Áudio desligado por padrão.** Sem áudio, o engine nem cria o pipeline de áudio.

## 6. Blindagem (robustez + segurança)

**Robustez**
- `DXGI_ERROR_DEVICE_REMOVED/RESET` (atualização de driver, TDR) → recriar o device e as swap chains sem reiniciar o processo.
- Explorer reiniciado/travado → re-attach (seção 4.1). Monitor adicionado/removido → reconstrução incremental.
- Suspensão/hibernação (`WM_POWERBROADCAST`), troca de sessão (`WM_WTSSESSION_CHANGE`) e RDP (`SM_REMOTESESSION`) → pausar e restaurar.
- Arquivo de vídeo removido/corrompido → fallback para o wallpaper original do usuário e aviso na bandeja.
- **Restaurar o wallpaper original** ao sair, inclusive após crash: na próxima inicialização o estado "sujo" é detectado e limpo. `SystemParametersInfoW(SPI_SETDESKWALLPAPER)` força o redesenho.
- Crash handler com minidump em `%LOCALAPPDATA%\Ipotyva\crash\` (opt-in para envio manual em issue).

**Segurança / hardening**
- Linker: `/DYNAMICBASE /HIGHENTROPYVA /NXCOMPAT /guard:cf /CETCOMPAT`. Compilador: `/sdl /Qspectre /GS /W4 /WX`.
- No início do `wWinMain`: `SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32)` e `SetDllDirectoryW(L"")`, para evitar DLL hijacking.
- `SetProcessMitigationPolicy`: bloquear imagens remotas/baixa integridade e exigir *extension points disable* sempre que não quebrar o MF.
- `HeapSetInformation(HeapEnableTerminationOnCorruption)`.
- Roda **sem admin** (`asInvoker`). Nada em HKLM, nenhum serviço.
- Parser de INI defensivo: limites de tamanho e validação de caminho com `GetFullPathNameW` e checagem de existência.
- Assinatura de código (Authenticode) recomendada antes da versão pública, para evitar SmartScreen e falso positivo de antivírus.

## 7. Estrutura do repositório

```
Ipotyva/
├─ .github/
│  ├─ workflows/ci.yml          # build x64+ARM64, Debug/Release, /analyze
│  ├─ workflows/release.yml     # tag v* → zip + SHA256 em Release
│  ├─ workflows/codeql.yml
│  ├─ ISSUE_TEMPLATE/ (bug.yml, feature.yml)
│  └─ PULL_REQUEST_TEMPLATE.md
├─ cmake/                       # CompilerFlags.cmake (hardening)
├─ docs/                        # ARCHITECTURE.md, COMPAT_MATRIX.md, adr/
├─ res/                         # app.manifest, app.rc, ícones, versioninfo
├─ src/
│  ├─ main.cpp
│  ├─ core/ desktop/ display/ render/ media/ policy/ ui/ config/ sys/ diag/ util/
├─ tests/                       # testes unitários (framework mínimo próprio) p/ config, util, policy
├─ .clang-format  .clang-tidy  .editorconfig  .gitattributes  .gitignore
├─ CMakeLists.txt  CMakePresets.json
├─ LICENSE  README.md  CONTRIBUTING.md  SECURITY.md  CODE_OF_CONDUCT.md  CHANGELOG.md
```

**Build:** CMake + Ninja/MSBuild com MSVC (VS 2022 17.10+ ou VS 2026). Os presets ficam em `CMakePresets.json` (`x64-debug`, `x64-release`, `arm64-release`).

## 8. Matriz de testes de compatibilidade

| SO | Build | Arch | Layout WorkerW | Prioridade |
|---|---|---|---|---|
| Win10 LTSC 2021 / 22H2 | 19044 / 19045 | x64 | clássico | alta |
| Win11 23H2 | 22631 | x64 | clássico | média |
| Win11 24H2 / LTSC 2024 | 26100 | x64/ARM64 | **novo** | **alta** |
| Win11 25H2 | 26200 | x64/ARM64 | novo | **alta** |
| Win11 26H1 | 28000 | **ARM64** | novo | média |
| Win11 26H2 | (a confirmar) | x64/ARM64 | novo | alta |

Use VMs Hyper-V para x64. Para ARM64, um dispositivo Snapdragon ou VM ARM. O teste manual cobre: anexar, matar o Explorer, trocar DPI, plugar monitor, suspender, bloquear, abrir um jogo em fullscreen, ligar e desligar da tomada e atualizar o driver de GPU.

## 9. Git e GitHub

- **Fluxo:** trunk-based. `main` sempre compilável e protegida (PR + CI verde obrigatórios). Branches `feat/*`, `fix/*`, `docs/*`.
- **Commits:** Conventional Commits (`feat:`, `fix:`, `perf:`...) → CHANGELOG gerado.
- **Versionamento:** SemVer (`v0.x` até estabilizar). A tag `vX.Y.Z` dispara o `release.yml`, e a versão é injetada no `VERSIONINFO` via CMake.
- **`.gitattributes`:** `* text=auto eol=lf`, `*.rc`/`*.sln` com `eol=crlf`, binários (`*.ico`, `*.mp4`) marcados como `binary`. Vídeos de teste ficam fora do repo ou em Git LFS.
- **CI (GitHub Actions `windows-latest`):** matriz {x64, ARM64} × {Debug, Release}, `/analyze`, clang-tidy, testes unitários, upload de artefato.
- **Checklist antes de tornar público:** revisar o histórico (sem segredos ou caminhos pessoais), rodar secret scanning, escolher a licença, preencher README/CONTRIBUTING/SECURITY, ativar Discussions, CodeQL, Dependabot (só para Actions) e *private vulnerability reporting*.

## 10. Roadmap

| Marco | Entrega | Critério de pronto |
|---|---|---|
| **M0 — Fundação** | Repo, CMake, presets, flags de hardening, manifesto, CI, janela vazia, single-instance | CI verde x64+ARM64 |
| **M1 — Desktop** | `DesktopHost` nos dois layouts + re-attach, com uma cor sólida desenhada atrás dos ícones | Sobrevive a `taskkill /f /im explorer.exe` no Win10 e no Win11 25H2 |
| **M2 — Vídeo** | D3D11 + MF Media Engine, loop, scaling, 1 monitor | 1080p H.264 < 1% CPU e < 40 MB |
| **M3 — Multimonitor/DPI** | Uma swap chain por monitor, hotplug, DPI | Plug/unplug sem glitch |
| **M4 — Política** | Pausa por fullscreen, bateria, lock, display off, RDP | 0% CPU quando pausado |
| **M5 — UX** | Bandeja, diálogo de arquivo, config INI, autostart, restaurar wallpaper | Uso completo sem editar arquivos |
| **M6 — Blindagem** | Device-lost, crash dump, mitigations, fuzz do parser INI, testes da matriz | Matriz 100% verde |
| **v1.0 público** | Assinatura, docs, release | Repo público |

## 11. Decisões tomadas (19/12/2026)
| Tema | Decisão |
|---|---|
| Licença | **GPL-3.0-or-later** |
| Alvo de compilação | `NTDDI_WIN10_19H1` (Win10 1903, build 18362) |
| Suporte oficial/testado | Win10 21H2/22H2 (incl. LTSC 2021) e todas as versões do Win11 da matriz |
| Interface | Bandeja **+ janela de configurações** em Win32 puro |
| Escopo v1 | **Um único vídeo em loop preenchendo todos os monitores** (playlist, vídeo por monitor e áudio ficam para depois) |
| Distribuição | **Instalador** (proposta: MSI via WiX, bom para implantação via GPO/Intune em LTSC) no M5 |
| Idiomas (v1) | **Português (`pt-BR`) e Inglês (`en-US`)**, detecção automática + seletor nas configurações |
| Identidade visual | **Flor do Amanhecer** (coral-ipê + Verde-Mata `#2EA67D`), janela única nativa Win32/Mica ([DESIGN.pt-BR.md](DESIGN.pt-BR.md)) |
| Nome / repo | **Ipotyva** / `Ipotyva_wallpaper` |

Com isso, a linha do Win10 LTSC 2019 (1809) sai da matriz de testes.
