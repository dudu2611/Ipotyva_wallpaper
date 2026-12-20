// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#include "diag/Log.h"

#include "Version.h"

#include <windows.h>
#include <strsafe.h>

#include <cstdarg>
#include <cstdint>

namespace ipotyva::diag
{
namespace
{

constexpr std::size_t kMinMaxFileBytes = 1024;
constexpr std::size_t kMaxPathBuf = 512;
constexpr std::size_t kMaxFileLineChars = 1160;
// Worst-case UTF-8 expansion for BMP wchar_t is 3 bytes/char (+1 for NUL).
constexpr std::size_t kMaxUtf8LineBytes = kMaxFileLineChars * 3 + 1;

SRWLOCK g_logLock = SRWLOCK_INIT;
HANDLE g_logFile = INVALID_HANDLE_VALUE;
wchar_t g_logDir[kMaxPathBuf]{};
std::size_t g_maxFileBytes = 256 * 1024;
std::size_t g_currentBytes = 0;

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

void BuildLogPath(wchar_t* dst, std::size_t dstCount, const wchar_t* suffix) noexcept
{
    (void)::StringCchPrintfW(dst, dstCount, L"%s\\ipotyva.log%s", g_logDir, suffix);
}

void CloseLogFileLocked() noexcept
{
    if (g_logFile != INVALID_HANDLE_VALUE)
    {
        (void)::FlushFileBuffers(g_logFile);
        ::CloseHandle(g_logFile);
        g_logFile = INVALID_HANDLE_VALUE;
    }
}

bool OpenLogFileLocked(DWORD creationDisposition) noexcept
{
    wchar_t path[kMaxPathBuf]{};
    BuildLogPath(path, ARRAYSIZE(path), L"");

    g_logFile = ::CreateFileW(path, FILE_APPEND_DATA | SYNCHRONIZE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              nullptr, creationDisposition, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (g_logFile == INVALID_HANDLE_VALUE)
    {
        g_currentBytes = 0;
        return false;
    }

    LARGE_INTEGER size{};
    if (::GetFileSizeEx(g_logFile, &size) && size.QuadPart > 0)
    {
        g_currentBytes = static_cast<std::size_t>(size.QuadPart);
    }
    else
    {
        g_currentBytes = 0;
    }
    return true;
}

void RotateLogsLocked() noexcept
{
    CloseLogFileLocked();

    wchar_t path0[kMaxPathBuf]{};
    wchar_t path1[kMaxPathBuf]{};
    wchar_t path2[kMaxPathBuf]{};
    BuildLogPath(path0, ARRAYSIZE(path0), L"");
    BuildLogPath(path1, ARRAYSIZE(path1), L".1");
    BuildLogPath(path2, ARRAYSIZE(path2), L".2");

    (void)::DeleteFileW(path2);
    (void)::MoveFileExW(path1, path2, MOVEFILE_REPLACE_EXISTING);
    (void)::MoveFileExW(path0, path1, MOVEFILE_REPLACE_EXISTING);

    if (!OpenLogFileLocked(CREATE_ALWAYS))
    {
        // Fallback if a transient AV/editor lock prevented replacing ipotyva.log.
        (void)OpenLogFileLocked(OPEN_ALWAYS);
    }
}

void WriteUtf8LineLocked(const wchar_t* wideLine) noexcept
{
    if (g_logFile == INVALID_HANDLE_VALUE || !wideLine || wideLine[0] == L'\0')
    {
        return;
    }

    char utf8[kMaxUtf8LineBytes]{};
    const int bytes = ::WideCharToMultiByte(CP_UTF8, 0, wideLine, -1, utf8, static_cast<int>(sizeof(utf8)),
                                            nullptr, nullptr);
    if (bytes <= 1)
    {
        return;
    }

    const std::size_t payloadLen = static_cast<std::size_t>(bytes - 1);
    if (g_currentBytes > 0 && (g_currentBytes + payloadLen) > g_maxFileBytes)
    {
        RotateLogsLocked();
    }
    if (g_logFile == INVALID_HANDLE_VALUE)
    {
        return;
    }

    DWORD written = 0;
    if (::WriteFile(g_logFile, utf8, static_cast<DWORD>(payloadLen), &written, nullptr))
    {
        g_currentBytes += written;
    }
}

} // namespace

bool InitializeFileLogging(std::wstring_view logDir, std::size_t maxFileBytes) noexcept
{
    if (logDir.empty() || logDir.size() >= (kMaxPathBuf - 32))
    {
        return false;
    }

    ::AcquireSRWLockExclusive(&g_logLock);
    CloseLogFileLocked();

    (void)::StringCchCopyNW(g_logDir, ARRAYSIZE(g_logDir), logDir.data(), logDir.size());
    // Strip trailing slashes so path concatenation stays uniform.
    std::size_t len = 0;
    if (SUCCEEDED(::StringCchLengthW(g_logDir, ARRAYSIZE(g_logDir), &len)))
    {
        while (len > 0 && (g_logDir[len - 1] == L'\\' || g_logDir[len - 1] == L'/'))
        {
            g_logDir[--len] = L'\0';
        }
    }

    g_maxFileBytes = (maxFileBytes >= kMinMaxFileBytes) ? maxFileBytes : kMinMaxFileBytes;
    (void)::CreateDirectoryW(g_logDir, nullptr);

    const bool opened = OpenLogFileLocked(OPEN_ALWAYS);
    if (opened && g_currentBytes >= g_maxFileBytes)
    {
        RotateLogsLocked();
    }
    const bool ready = (g_logFile != INVALID_HANDLE_VALUE);
    ::ReleaseSRWLockExclusive(&g_logLock);
    return ready;
}

void ShutdownFileLogging() noexcept
{
    ::AcquireSRWLockExclusive(&g_logLock);
    CloseLogFileLocked();
    g_logDir[0] = L'\0';
    g_currentBytes = 0;
    ::ReleaseSRWLockExclusive(&g_logLock);
}

void TryShutdownFileLoggingOnCrash() noexcept
{
    if (::TryAcquireSRWLockExclusive(&g_logLock) != 0)
    {
        CloseLogFileLocked();
        g_logDir[0] = L'\0';
        g_currentBytes = 0;
        ::ReleaseSRWLockExclusive(&g_logLock);
    }
}

void LogSystemBanner() noexcept
{
#if defined(_M_ARM64)
    constexpr const wchar_t* kArch = L"ARM64";
#elif defined(_M_X64)
    constexpr const wchar_t* kArch = L"x64";
#else
    constexpr const wchar_t* kArch = L"unknown";
#endif

    DWORD major = 0;
    DWORD minor = 0;
    DWORD build = 0;
    using FnRtlGetVersion = LONG(WINAPI*)(PRTL_OSVERSIONINFOW);
    if (const HMODULE ntdll = ::GetModuleHandleW(L"ntdll.dll"))
    {
        const auto rtlGetVersion =
            reinterpret_cast<FnRtlGetVersion>(::GetProcAddress(ntdll, "RtlGetVersion"));
        if (rtlGetVersion)
        {
            RTL_OSVERSIONINFOW ver{};
            ver.dwOSVersionInfoSize = sizeof(ver);
            if (rtlGetVersion(&ver) == 0)
            {
                major = ver.dwMajorVersion;
                minor = ver.dwMinorVersion;
                build = ver.dwBuildNumber;
            }
        }
    }

    DWORD ubr = 0;
    DWORD ubrSize = sizeof(ubr);
    (void)::RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"UBR",
                         RRF_RT_REG_DWORD, nullptr, &ubr, &ubrSize);

    IPO_LOG_INFO(L"Ipotyva v%s (%s) starting on Windows %lu.%lu.%lu.%lu (PID=%lu)", IPOTYVA_VERSION_STRING_W,
                 kArch, major, minor, build, ubr, ::GetCurrentProcessId());
}

void Log(Level level, const wchar_t* format, ...) noexcept
{
#if !defined(IPOTYVA_DEBUG)
    if (level == Level::Debug)
    {
        return;
    }
#endif

    wchar_t message[1024]{};
    va_list args;
    va_start(args, format);
    // STRSAFE truncation is intentional: diagnostics must never fail the caller.
    (void)::StringCchVPrintfW(message, ARRAYSIZE(message), format, args);
    va_end(args);

    SYSTEMTIME st{};
    ::GetLocalTime(&st);

    wchar_t fileLine[kMaxFileLineChars]{};
    (void)::StringCchPrintfW(fileLine, ARRAYSIZE(fileLine),
                             L"%04u-%02u-%02u %02u:%02u:%02u.%03u [%s][T%lu] %s\r\n", st.wYear, st.wMonth,
                             st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, LevelTag(level),
                             ::GetCurrentThreadId(), message);

    wchar_t dbgLine[1120]{};
    (void)::StringCchPrintfW(dbgLine, ARRAYSIZE(dbgLine), L"[Ipotyva][%s][T%lu] %s\n", LevelTag(level),
                             ::GetCurrentThreadId(), message);
    ::OutputDebugStringW(dbgLine);

    ::AcquireSRWLockExclusive(&g_logLock);
    WriteUtf8LineLocked(fileLine);
    ::ReleaseSRWLockExclusive(&g_logLock);
}

} // namespace ipotyva::diag
