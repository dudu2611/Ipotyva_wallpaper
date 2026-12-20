# Changelog

All notable changes to this project are documented here.
The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and the project uses [Semantic Versioning](https://semver.org/).

## [Unreleased]

## [1.0.0] - 2026-12-19

First public stable release of **Ipotyva** — lightweight, hardened, pure-Windows-SDK video wallpaper for Windows 10 and Windows 11 (`x64` and `ARM64`).

### Added
- **Desktop host (`desktop/DesktopTopology`, `desktop/DesktopHost`):**
  - Runtime desktop topology detection supporting both classic `WorkerW` (Windows 10 21H2/22H2/LTSC 2021 and Windows 11 23H2) and Raised Desktop (`Progman` + layered child behind `SHELLDLL_DefView` on Windows 11 24H2/LTSC 2024, 25H2, 26H1 ARM64, and 26H2+), plus safe `HWND_BOTTOM` fallback.
  - Automatic recovery after `explorer.exe` restarts (`TaskbarCreated` + bounded backoff re-attach) and non-destructive restore of the original Windows wallpaper (preserving Windows Spotlight and Slideshow).
- **GPU video engine (`media/MfRuntime`, `media/VideoSource`, `render/ScaleLayout`, `render/D3D11Context`, `render/VideoRenderer`):**
  - Hardware DXVA decoding via Media Foundation (`IMFMediaEngineEx` frame-server, `MF_MEDIA_ENGINE_FORCEMUTE | MF_MEDIA_ENGINE_DISABLE_LOCAL_PLUGINS`) + Direct3D 11 / DXGI flip-model (`FLIP_DISCARD` + waitable latency) with offscreen D3D11 staging texture + `CopyResource` and `IDXGIDevice3::Trim()` on pause.
  - Adaptive frame-interval pacing, 240 ms ease-out fade-in, `Fill` / `Fit` / `Stretch` / `Center` scaling, dynamic `mfplat.dll` loading (graceful Windows N/KN detection), and automatic `DXGI_ERROR_DEVICE_REMOVED`/`RESET` recovery.
- **Multi-monitor & DPI (`display/MonitorManager`):**
  - `PerMonitorV2` physical monitor enumeration, one `WallpaperSurface` + `IDXGISwapChain2` per monitor decoding the video once on the GPU, flicker-free incremental hot-plug/unplug/resize reconciliation, and chained Z-order behind `SHELLDLL_DefView`.
- **Zero-polling playback policy (`policy/PolicyRules`, `policy/PlaybackPolicy`):**
  - Event-driven auto-pause (`0.00%` CPU + EcoQoS when paused) for fullscreen/borderless apps, maximized windows (`pause_on_maximized=1` default), battery & Energy Saver, display off, system suspend/resume, session lock, and Remote Desktop (RDP).
- **Native Win32 UX & localization (`ui/SettingsWindow`, `ui/TrayIcon`, `ui/Theme`, `ui/VideoThumbnail`, `i18n/Strings`, `config/Config`, `sys/Autostart`):**
  - Single-window Win32 + Direct2D/DirectWrite Settings UI with Windows 11 Mica backdrop (solid fallback on Win10), live Light/Dark/High Contrast & Windows Accent themes, static 16:9 video preview thumbnail with metadata, `IFileOpenDialog` picker, and full keyboard navigation.
  - Multi-resolution *Flor do Amanhecer + Verde-Mata* app icon and 8 adaptive monochrome system tray icons (Light/Dark taskbar × Active/Paused/Idle/Error).
  - Bilingual localization (`pt-BR` and `en-US`) with automatic Windows language detection and live switching, atomic UTF-8 INI persistence in `%LOCALAPPDATA%\Ipotyva\config.ini`, per-user `HKCU\...\Run` autostart, and CLI flags (`--settings`, `--minimized`, `--video`, `--scale`, `--toggle-pause`, `--probe`, `--quit`).
- **Hardening, diagnostics & distribution (`sys/Hardening`, `diag/Log`, `diag/CrashHandler`, `installer/`, `site/`, `.github/`):**
  - Compiler/linker hardening (`/guard:cf`, `/CETCOMPAT`, `/HIGHENTROPYVA`, `/Qspectre`, `/sdl`, `/W4 /WX`, static `/MT`, `< 500 KB`), System32-only DLL loading, process mitigations, `MEMORY_PRIORITY_LOW`, and dynamic EcoQoS (`sys::SetIdleEcoQos`).
  - Bounded rotating UTF-8 file logger (`%LOCALAPPDATA%\Ipotyva\logs\ipotyva.log`, max 3 × 256 KB) with `ntdll!RtlGetVersion` system banner, SEH MiniDump crash handler (`%LOCALAPPDATA%\Ipotyva\crash\`, non-blocking log flush, 5-dump retention), and dirty-shutdown desktop recovery (`Progman` + classic `WorkerW`).
  - Per-user WiX MSI installer (`x64` & `ARM64`, silent `/qn` support, `<util:CloseApplication CloseMessage="yes" />`, transactional deferred `--remove-autostart` cleanup) and portable `.zip` archives with `SHA256SUMS.txt`.
  - Automated CI (`x64`/`ARM64` Debug/Release + MSI + `/analyze`), CodeQL C++ security scanning, Dependabot for GitHub Actions, release workflow, and zero-JS bilingual GitHub Pages download site (`site/`).
  - 47 automated unit tests (including a 512-iteration deterministic INI parser fuzzer, topology, scaling, policy, monitor, logging, crash pruning, and dirty-shutdown suites) and compatibility documentation ([docs/COMPAT_MATRIX.md](docs/COMPAT_MATRIX.md)).

[Unreleased]: https://github.com/dudu2611/Ipotyva_wallpaper/compare/v1.0.0...HEAD
[1.0.0]: https://github.com/dudu2611/Ipotyva_wallpaper/releases/tag/v1.0.0
