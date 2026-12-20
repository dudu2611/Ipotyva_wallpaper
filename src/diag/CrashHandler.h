// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
//
// SEH unhandled-exception MiniDump writer (dynamically loading dbghelp.dll from System32)
// and dirty-shutdown desktop recovery marker.
#pragma once

#include <cstddef>
#include <string_view>

namespace ipotyva::diag
{

// Installs the process-wide SEH unhandled exception filter writing compact MiniDumps to
// `<crashDir>\Ipotyva-YYYYMMDD-HHMMSS-<pid>.dmp` with zero C++ heap allocations inside our
// exception-filter wrapper (pre-allocated path buffers; dbghelp.dll loaded dynamically on demand).
// Prunes existing dumps so at most `maxDumps` files are retained.
void InstallCrashHandler(std::wstring_view crashDir, std::size_t maxDumps = 5) noexcept;

// Keeps at most `maxDumps` most recent `Ipotyva-*.dmp` files in `crashDir`, deleting older ones.
void PruneOldCrashDumps(std::wstring_view crashDir, std::size_t maxDumps = 5) noexcept;

// Dirty-shutdown desktop recovery:
// MarkDesktopSessionActive() writes `<appDataDir>\.desktop_active` when wallpaper attaches;
// ClearDesktopSessionActive() removes it on clean Detach().
// If CheckAndRecoverDirtyShutdown() finds the marker on startup, it removes it and triggers a
// non-destructive desktop repaint so the user's original wallpaper is cleanly restored.
[[nodiscard]] bool CheckAndRecoverDirtyShutdown(std::wstring_view appDataDir) noexcept;
void MarkDesktopSessionActive(std::wstring_view appDataDir) noexcept;
void ClearDesktopSessionActive(std::wstring_view appDataDir) noexcept;

} // namespace ipotyva::diag
