# Ipotyva

> Lightweight, hardened video wallpaper for Windows 10 and 11.
> *Ipotyva* means "flower" in Tupi.

**Status:** early development (milestone M0, foundation). Not usable yet.

## Goals

- **Pure Windows SDK:** C++20 with Win32, Direct3D 11, and Media Foundation. No third-party libraries.
- **Extremely light:** fully GPU-accelerated decode and present, ~0% CPU when paused, single small `.exe`, no runtime redistributables.
- **Hardened:** CFG, CET, Spectre mitigations, a restricted DLL search path, and process mitigation policies. Never runs elevated.
- **Robust:** survives Explorer restarts, GPU driver resets, monitor hot-plug, DPI changes, sleep, and session lock.

## Supported Windows versions

| Windows | Support |
|---|---|
| Windows 10 21H2 / 22H2 (incl. LTSC 2021) | Official |
| Windows 11 23H2, 24H2 (incl. LTSC 2024), 25H2, 26H1 (ARM64), 26H2 | Official |
| Windows 10 1903 – 21H1 | Builds target 1903 (`NTDDI_WIN10_19H1`), best effort, untested |

Architectures: **x64** and **ARM64**.

> **Video format:** MP4 (H.264) is the only format guaranteed on every edition. HEVC, VP9, and AV1 depend on optional codecs that LTSC editions usually lack. *N* editions require the Media Feature Pack.

## Building

Requirements:
- Visual Studio 2022 (17.10+) or newer, with the **Desktop development with C++** workload, the **MSVC ARM64 build tools** (optional), **Spectre-mitigated libs** for x64/ARM64, and a **Windows 11 SDK**
- CMake 3.25+ and Ninja (both ship with Visual Studio)

Run these from an **x64 Native Tools Command Prompt for VS**:

```bat
cmake --preset x64
cmake --build --preset x64-release
ctest --preset x64-release
```

For ARM64, use the **x64_arm64 Cross Tools Command Prompt** with `--preset arm64` and `arm64-release`.

The output is `build/<arch>/src/<Config>/Ipotyva.exe`.

## Architecture & Design

- Architecture & roadmap: [docs/ARCHITECTURE.pt-BR.md](docs/ARCHITECTURE.pt-BR.md)
- Visual & artistic direction: [docs/DESIGN.pt-BR.md](docs/DESIGN.pt-BR.md)

## License

Ipotyva is free software, licensed under the [GNU General Public License v3.0 or later](LICENSE).
