# Contributing to Ipotyva

Thanks for your interest in contributing to Ipotyva! Please open an issue before starting a large change so we can align on design and scope, and review our [Code of Conduct](CODE_OF_CONDUCT.md).

## Ground rules

1. **Windows SDK only.** Do not add third-party libraries, packages, or runtime dependencies. Build-time tools such as CMake and WiX are fine.
2. **C++20, MSVC, `/W4 /WX`.** Code must build warning-free for x64 and ARM64.
3. **No exceptions across API boundaries.** Win32 callbacks are `noexcept`. Report failures through return values and the log.
4. **RAII for every resource.** Use `util::UniqueResource` and `Microsoft::WRL::ComPtr`.
5. **No polling, no busy loops, no `timeBeginPeriod`.** Everything is event-driven.
6. Format with `.clang-format`. Every source file starts with `// SPDX-License-Identifier: GPL-3.0-or-later`.

## Workflow

- Use trunk-based development. Branch from `main` as `feat/…`, `fix/…`, `docs/…`, `perf/…`, `ci/…`, or `chore/…`.
- Write commit messages with [Conventional Commits](https://www.conventionalcommits.org/), for example `feat(desktop): reattach after explorer restart`.
- A PR needs green CI before merge. Prefer squash merges.
- Versions follow [SemVer](https://semver.org/). Releases are tagged `vX.Y.Z`.

## License of contributions

By contributing, you agree that your contributions are licensed under GPL-3.0-or-later.
