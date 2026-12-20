# Ipotyva

[![CI](https://github.com/dudu2611/Ipotyva_wallpaper/actions/workflows/ci.yml/badge.svg)](https://github.com/dudu2611/Ipotyva_wallpaper/actions/workflows/ci.yml)
[![CodeQL](https://github.com/dudu2611/Ipotyva_wallpaper/actions/workflows/codeql.yml/badge.svg)](https://github.com/dudu2611/Ipotyva_wallpaper/actions/workflows/codeql.yml)
[![License: GPL v3](https://img.shields.io/badge/License-GPLv3-2EA67D.svg)](LICENSE)
[![Platform](https://img.shields.io/badge/Windows-10%20%7C%2011%20(x64%20%26%20ARM64)-E86A33.svg)](#supported-windows-versions)

> Lightweight, hardened video wallpaper for Windows 10 and 11.
> *Ipotyva* means **"flower"** in Tupi.
>
> **Website & Quick-Start Guide (PT-BR / EN-US):** [dudu2611.github.io/Ipotyva_wallpaper](https://dudu2611.github.io/Ipotyva_wallpaper/)

## Highlights

- **Pure Windows SDK (zero third-party libraries):** C++20 with Win32, Direct3D 11 / DXGI flip model, Direct2D / DirectWrite, and Media Foundation (`IMFMediaEngineEx`). Static CRT (`/MT`) → single `< 500 KB` self-contained executable with no runtime redistributables.
- **Ultra-light & GPU-native:** Hardware DXVA video decode straight to GPU textures (decodes once across all monitors), adaptive frame-interval pacing, `< 0.5%` CPU during 1080p playback, and **`0.00%` CPU** + EcoQoS when paused.
- **Zero-polling auto-pause:** Event-driven pause on fullscreen apps/games, maximized windows, battery/Energy Saver, Remote Desktop (RDP), locked session, display off, and system suspend.
- **Native Windows 10/11 UX:** Single-column Win32 Settings window with Windows 11 Mica backdrop (solid fallback on Win10), live Light/Dark/High Contrast & accent color support, adaptive monochrome tray icon, static 16:9 preview thumbnail, and bilingual **`pt-BR` / `en-US`** UI.
- **Hardened & resilient:** `/guard:cf`, `/CETCOMPAT`, `/HIGHENTROPYVA`, `/Qspectre`, `/sdl`, System32-only DLL loading, `ProcessImageLoadPolicy`, `ProcessExtensionPointDisablePolicy`, `MEMORY_PRIORITY_LOW`, never runs elevated (`asInvoker`), survives Explorer restarts, GPU driver resets (`DXGI_ERROR_DEVICE_REMOVED`), and monitor hot-plug, with non-destructive restore of Windows Spotlight/Slideshow.
- **Diagnostics:** Bounded rotating UTF-8 logs (`%LOCALAPPDATA%\Ipotyva\logs\`), SEH MiniDump crash handler (`%LOCALAPPDATA%\Ipotyva\crash\`), and unclean-shutdown desktop recovery.

## Supported Windows Versions

| Windows | Support |
|---|---|
| Windows 10 21H2 / 22H2 (incl. LTSC 2021) | Official (`x64`) |
| Windows 11 23H2, 24H2 (incl. LTSC 2024), 25H2, 26H1 (`ARM64`), 26H2 | Official (`x64` & `ARM64`) |
| Windows 10 1903 – 21H1 | Minimum compile target (`NTDDI_WIN10_19H1`), best effort |

> **Video format:** **MP4 (H.264)** works on every supported edition (including LTSC without Microsoft Store). HEVC, VP9, and AV1 work when the corresponding Windows codecs are installed. Windows *N/KN* editions require the optional Media Feature Pack.

> **Known GPU Driver Issue:** See [docs/COMPAT_MATRIX.md](docs/COMPAT_MATRIX.md#known-issues) for details on the **AMD Adrenalin `26.12.1`** (RX 6000/7000) VCN concurrent video decoding driver regression.

## Installation

- **Download page (recommended for end users):** [dudu2611.github.io/Ipotyva_wallpaper](https://dudu2611.github.io/Ipotyva_wallpaper/)
- **MSI Installer (recommended):** Download `Ipotyva-x64.msi` (or `Ipotyva-arm64.msi` for ARM64 / Snapdragon; versioned `Ipotyva-<version>-<arch>.msi` files and `SHA256SUMS.txt` are also published) from [GitHub Releases](https://github.com/dudu2611/Ipotyva_wallpaper/releases/latest). Installs per-user into `%LOCALAPPDATA%\Programs\Ipotyva` with no UAC prompt (supports silent `/qn` enterprise/LTSC deployment).
- **Portable:** Download `Ipotyva-x64-portable.zip` (or `Ipotyva-arm64-portable.zip`) and run `Ipotyva.exe` directly.

## Command-Line Flags

| Flag | Description |
|---|---|
| `--settings` | Launch and immediately open the Settings window |
| `--minimized` | Start quietly in the system tray (used by Windows autostart) |
| `--video <path>` | Override video path for the current session |
| `--scale <mode>` | Override fit mode (`fill` \| `fit` \| `stretch` \| `center`) |
| `--toggle-pause` | Toggle manual pause on a running Ipotyva instance |
| `--probe` | Print detected desktop topology (`RaisedProgman` / `ClassicWorkerW`) and monitors |
| `--quit` | Gracefully stop a running Ipotyva instance and restore the original wallpaper |

## Building from Source

Requirements:
- Visual Studio 2022 (17.10+) or Visual Studio 2026 Build Tools with **Desktop development with C++**, **MSVC ARM64 build tools** (optional), **Spectre-mitigated libraries** for x64/ARM64, and **Windows 11 SDK**
- CMake 3.25+ and Ninja (both ship with Visual Studio)
- Optional (for building `.msi`): WiX Toolset CLI (`winget install WiXToolset.WiXCLI`)

Run from an **x64 Native Tools Command Prompt for VS**:

```bat
cmake --preset x64
cmake --build --preset x64-release
ctest --preset x64-release
```

For ARM64, use the **x64_arm64 Cross Tools Command Prompt** with `--preset arm64` and `arm64-release`.

To build the MSI installer after building Release:

```powershell
.\installer\build_msi.ps1 -Arch x64 -Version 1.0.0
```

## Architecture, Design & Community

- Architecture & roadmap: [docs/ARCHITECTURE.pt-BR.md](docs/ARCHITECTURE.pt-BR.md)
- Visual & artistic direction: [docs/DESIGN.pt-BR.md](docs/DESIGN.pt-BR.md)
- Compatibility matrix & known issues: [docs/COMPAT_MATRIX.md](docs/COMPAT_MATRIX.md)
- Changelog: [CHANGELOG.md](CHANGELOG.md)
- Contributing guide: [CONTRIBUTING.md](CONTRIBUTING.md)
- Code of conduct: [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md)
- Security policy: [SECURITY.md](SECURITY.md)

## License

Ipotyva is free software, licensed under the [GNU General Public License v3.0 or later](LICENSE).
