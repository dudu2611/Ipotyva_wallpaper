# Changelog

All notable changes to this project are documented here.
The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and the project uses [Semantic Versioning](https://semver.org/).

## [Unreleased]

### Added
- M1 desktop host (`desktop/DesktopTopology`, `desktop/DesktopHost`): runtime desktop topology detection supporting both classic `WorkerW` (Win10–Win11 23H2) and Raised Desktop (`Progman` + layered child behind `SHELLDLL_DefView` on Win11 24H2/LTSC 2024/25H2/26H1/26H2+), safe `HWND_BOTTOM` fallback, bounded backoff re-attach after Explorer restarts, non-destructive wallpaper restore on exit, `--probe`/`--quit` diagnostic flags, and topology unit tests.
- M0 foundation: CMake build with hardening flags, application manifest (PerMonitorV2, UTF-8, segment heap), process mitigations, single-instance guard, hidden host window with `TaskbarCreated` handling, unit test harness, and GitHub Actions CI for x64/ARM64.
