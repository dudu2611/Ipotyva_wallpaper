# Compatibility Matrix & Known Issues

Ipotyva compiles against `NTDDI_WIN10_19H1` (Windows 10 1903, Build 18362) using pure Windows SDK APIs (Win32, Direct3D 11/DXGI, Direct2D/DirectWrite, Media Foundation, Shell, WTS, Power, Shcore) with zero third-party runtime dependencies.

## Supported Windows Versions

| Windows Version | Build | Architecture | Desktop Topology | Official Status | Verification Notes |
|---|---|---|---|---|---|
| Windows 10 21H2 / 22H2 (incl. LTSC 2021) | 19044 / 19045 | x64 | Classic `WorkerW` | Official | Solid fallback backdrop (no Mica); MP4 H.264 native |
| Windows 11 23H2 | 22631 | x64 / ARM64 | Classic `WorkerW` | Official | Mica backdrop supported |
| Windows 11 24H2 (incl. LTSC 2024) | 26100 | x64 / ARM64 | Raised `Progman` | Official | Layered child Z-ordered behind `SHELLDLL_DefView`; H.264 native on LTSC |
| Windows 11 25H2 | 26200 | x64 / ARM64 | Raised `Progman` | Official | Same raised-desktop architecture as 24H2 |
| Windows 11 26H1 | 28000 | **ARM64** | Raised `Progman` | Official | Native ARM64 build verified in CI |
| Windows 11 26H2 | 26300+ | x64 / ARM64 | Raised `Progman` | Official | **Live-verified** on Build `26300.10251` (x64, RX 7600, 260 Hz) |
| Windows 10 1903 – 21H1 | 18362 – 19043 | x64 | Classic `WorkerW` | Best effort | Minimum compile target; not actively tested |

> **Windows N / KN editions:** Media Foundation (`mfplat.dll`) is loaded dynamically at runtime. If the Media Feature Pack is missing, Ipotyva stays running cleanly and shows a tray notification instructing the user to install the optional Windows Media Feature Pack.

> **Recommended video format:** **MP4 (H.264)** is guaranteed across all supported Windows editions (including LTSC without Microsoft Store). HEVC, VP9, and AV1 work when the corresponding Windows codec extensions are installed.

## Release Verification Checklist

Before cutting a public release tag (`vX.Y.Z`), verify each item on target VMs/hardware:

- [x] **Raised Desktop attachment** (`Progman` → `SHELLDLL_DefView` → `WallpaperSurface` → `WorkerW`) — verified on Win11 26H2 (`26300.10251`)
- [x] **Explorer restart resilience** (`taskkill /f /im explorer.exe` + restart) — `TaskbarCreated` recreates tray icon and re-attaches wallpaper with bounded backoff
- [x] **Non-destructive wallpaper restore** — exiting or removing the video preserves Windows Spotlight / Slideshow without mutating registry wallpaper paths
- [x] **CPU & idle budget** — `< 0.5%` CPU playing 1080p H.264; **`0.00%` (`0 ms`)** CPU when paused (fullscreen, maximized, manual, lock, display off, battery, RDP)
- [x] **Binary size & zero dependencies** — `< 500 KB` standalone `/MT` executable on both `x64` and `ARM64`
- [x] **PerMonitorV2 DPI & Settings UI** — crisp text, zero overlap, Light/Dark/High Contrast + Mica, bilingual `pt-BR` / `en-US`, clean dropdown toggle
- [x] **Diagnostics & crash safety** — rotating logs in `%LOCALAPPDATA%\Ipotyva\logs\`, SEH MiniDump writer in `%LOCALAPPDATA%\Ipotyva\crash\`, dirty-shutdown desktop recovery
- [ ] **Win10 LTSC 2021 & Win11 24H2 LTSC VM pass** — pending physical/VM hardware verification (classic `WorkerW` topology unit-tested & CI-built cleanly)
- [ ] **ARM64 device / VM pass** — pending Snapdragon / ARM64 hardware verification (native ARM64 binary & MSI built cleanly in CI)

## Known Issues

### AMD Radeon RX 6000 / RX 7000 — Adrenalin `26.12.1` (`32.0.32031.5009`) VCN Video Micro-Looping

- **Affected configurations:** AMD Radeon RX 6000 and RX 7000 series GPUs (confirmed on **AMD Radeon RX 7600** running **AMD Software: Adrenalin Edition `26.12.1`**, driver `32.0.32031.5009`, released December 2026).
- **Symptom:** When a hardware-decoded video wallpaper is loaded alongside another DXVA/D3D11VA video consumer (for example, watching YouTube in Google Chrome / Edge / Firefox, or playing media in VLC / Discord), either the wallpaper or the browser video may become stuck rapidly flickering back and forth across a ~15–20 frame window while audio plays normally. Removing and re-adding the video in Ipotyva can shift the glitch to the browser video player.
- **Root cause:** Confirmed driver-level regression in AMD Adrenalin `26.12.1`'s VCN (Video Core Next) hardware video decoder affecting multi-session DXVA/D3D11VA decoding across browsers and video players on Windows 11. Even an idle/paused DXVA session retained in VRAM can trigger the driver bug in Adrenalin `26.12.1`.
- **What Ipotyva already mitigates:**
  - Automatically pauses playback (`0%` VCN decode traffic) and calls `IDXGIDevice3::Trim()` when any opaque window is maximized or fullscreen.
  - Decouples `IMFMediaEngine::TransferVideoFrame` from `DXGI_SWAP_EFFECT_FLIP_DISCARD` back buffers via a dedicated offscreen D3D11 texture + GPU `CopyResource`.
  - Uses `MF_MEDIA_ENGINE_FORCEMUTE | MF_MEDIA_ENGINE_DISABLE_LOCAL_PLUGINS` and tears down the entire D3D11/DXVA/Media Engine pipeline when the video is removed.
- **Workarounds (until AMD ships a fixed driver):**
  1. **Recommended:** Roll back AMD Adrenalin from `26.12.1` to **`26.11.2`** (or update to a newer AMD release that fixes the VCN regression).
  2. **Temporary browser workaround:** Disable *"Use graphics acceleration when available"* in Chrome/Edge settings while on Adrenalin `26.12.1`.
