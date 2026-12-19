// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#include "diag/Log.h"

#include <windows.h>
#include <strsafe.h>

#include <cstdarg>

namespace ipotyva::diag
{
namespace
{

const wchar_t* LevelTag(Level level) noexcept
{
    switch (level)
    {
    case Level::Debug:
        return L"DBG";
    case Level::Info:
        return L"INF";
    case Level::Warning:
        return L"WRN";
    case Level::Error:
        return L"ERR";
    }
    return L"???";
}

} // namespace

void Log(Level level, const wchar_t* format, ...) noexcept
{
#if !defined(IPOTYVA_DEBUG)
    if (level == Level::Debug)
    {
        return;
    }
#endif

    wchar_t message[1024];
    va_list args;
    va_start(args, format);
    // STRSAFE_IGNORE_NULLS / truncation are fine: diagnostics must never fail the caller.
    (void)::StringCchVPrintfW(message, ARRAYSIZE(message), format, args);
    va_end(args);

    wchar_t line[1100];
    (void)::StringCchPrintfW(line, ARRAYSIZE(line), L"[Ipotyva][%s][T%lu] %s\n", LevelTag(level),
                             ::GetCurrentThreadId(), message);
    ::OutputDebugStringW(line);
}

} // namespace ipotyva::diag
