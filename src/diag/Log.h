// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
//
// Thread-safe diagnostics logger with OutputDebugStringW output and bounded rotating
// UTF-8 file sink in %LOCALAPPDATA%\Ipotyva\logs\ipotyva.log (max 3 x 256 KB).
#pragma once

#include <cstddef>
#include <string_view>

namespace ipotyva::diag
{

enum class Level
{
    Debug,
    Info,
    Warning,
    Error,
};

// Enables rotating UTF-8 file logging under `logDir` (creates directory if needed).
// Safe to omit (e.g. in CLI probe/quit helpers or unit tests), in which case logs go to OutputDebugStringW only.
bool InitializeFileLogging(std::wstring_view logDir, std::size_t maxFileBytes = 256 * 1024) noexcept;

// Flushes and closes the active log file handle.
void ShutdownFileLogging() noexcept;

// Non-blocking variant safe to invoke from an SEH unhandled exception filter: acquires the log
// lock via TryAcquireSRWLockExclusive and flushes/closes only if immediately uncontended.
void TryShutdownFileLoggingOnCrash() noexcept;

// Logs app version, CPU architecture, and true Windows build number (via ntdll!RtlGetVersion).
void LogSystemBanner() noexcept;

// printf-style formatting (wide). Truncates safely at 1024 characters. Never throws.
void Log(Level level, const wchar_t* format, ...) noexcept;

} // namespace ipotyva::diag

#define IPO_LOG_DEBUG(...) ::ipotyva::diag::Log(::ipotyva::diag::Level::Debug, __VA_ARGS__)
#define IPO_LOG_INFO(...) ::ipotyva::diag::Log(::ipotyva::diag::Level::Info, __VA_ARGS__)
#define IPO_LOG_WARN(...) ::ipotyva::diag::Log(::ipotyva::diag::Level::Warning, __VA_ARGS__)
#define IPO_LOG_ERROR(...) ::ipotyva::diag::Log(::ipotyva::diag::Level::Error, __VA_ARGS__)
