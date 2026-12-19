# Changelog

All notable changes to this project are documented here.
The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and the project uses [Semantic Versioning](https://semver.org/).

## [Unreleased]

### Added
- M3 multi-monitor & DPI (`display/MonitorManager`, multi-surface `DesktopHost`, multi-swap-chain `VideoRenderer`): PerMonitorV2 physical monitor enumeration with per-monitor DPI, deterministic hotplug diffing, one `WallpaperSurface` + `IDXGISwapChain2` per monitor decoding the video once on the GPU, flicker-free incremental plug/unplug/resize reconciliation, non-blocking secondary-monitor refresh sync, chained Z-order behind `SHELLDLL_DefView`, `--probe` monitor diagnostics, and 5 new monitor unit tests.
- M2 video engine (`media/MfRuntime`, `media/VideoSource`, `render/ScaleLayout`, `render/D3D11Context`, `render/VideoRenderer`): GPU-accelerated DXVA video decoding via Media Foundation (`IMFMediaEngineEx` frame-server) + Direct3D 11 / DXGI flip-model (`FLIP_DISCARD` + waitable frame latency) on a dedicated render thread, adaptive frame-interval pacing, 240 ms ease-out fade-in, `Fill`/`Fit`/`Stretch`/`Center` scaling, dynamic `mfplat.dll` loading (graceful detection on Windows N/KN), automatic `DXGI_ERROR_DEVICE_REMOVED`/`RESET` recovery, Explorer-restart surface swap, `--video`/`--scale` CLI flags, and scaling unit tests.
- M1 desktop host (`desktop/DesktopTopology`, `desktop/DesktopHost`): runtime desktop topology detection supporting both classic `WorkerW` (Win10–Win11 23H2) and Raised Desktop (`Progman` + layered child behind `SHELLDLL_DefView` on Win11 24H2/LTSC 2024/25H2/26H1/26H2+), safe `HWND_BOTTOM` fallback, bounded backoff re-attach after Explorer restarts, non-destructive wallpaper restore on exit, `--probe`/`--quit` diagnostic flags, and topology unit tests.
- M0 foundation: CMake build with hardening flags, application manifest (PerMonitorV2, UTF-8, segment heap), process mitigations, single-instance guard, hidden host window with `TaskbarCreated` handling, unit test harness, and GitHub Actions CI for x64/ARM64.
