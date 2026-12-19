// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
//
// Minimal diagnostics logger. M0: OutputDebugString only (visible in DebugView / debugger).
// M6 adds a rotating file sink in %LOCALAPPDATA%\Ipotyva\logs.
#pragma once

namespace ipotyva::diag
{

enum class Level
{
    Debug,
    Info,
    Warning,
    Error,
};

// printf-style formatting (wide). Truncates safely at 1024 characters.
void Log(Level level, const wchar_t* format, ...) noexcept;

} // namespace ipotyva::diag

#define IPO_LOG_DEBUG(...) ::ipotyva::diag::Log(::ipotyva::diag::Level::Debug, __VA_ARGS__)
#define IPO_LOG_INFO(...) ::ipotyva::diag::Log(::ipotyva::diag::Level::Info, __VA_ARGS__)
#define IPO_LOG_WARN(...) ::ipotyva::diag::Log(::ipotyva::diag::Level::Warning, __VA_ARGS__)
#define IPO_LOG_ERROR(...) ::ipotyva::diag::Log(::ipotyva::diag::Level::Error, __VA_ARGS__)
