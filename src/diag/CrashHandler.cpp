// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#include "diag/CrashHandler.h"

#include "desktop/DesktopTopology.h"
#include "diag/Log.h"
#include "util/UniqueHandle.h"

#include <windows.h>
#include <dbghelp.h>
#include <strsafe.h>

#include <algorithm>
#include <atomic>
#include <string>
#include <vector>

namespace ipotyva::diag
{
namespace
{

constexpr std::size_t kCrashDirCap = 512;

wchar_t g_crashDir[kCrashDirCap]{};
std::atomic_flag g_dumpInProgress = ATOMIC_FLAG_INIT;

using FnMiniDumpWriteDump = BOOL(WINAPI*)(HANDLE, DWORD, HANDLE, MINIDUMP_TYPE,
                                          PMINIDUMP_EXCEPTION_INFORMATION,
                                          PMINIDUMP_USER_STREAM_INFORMATION, PMINIDUMP_CALLBACK_INFORMATION);

LONG WINAPI UnhandledExceptionHandler(EXCEPTION_POINTERS* exceptionInfo) noexcept
{
    if (g_dumpInProgress.test_and_set(std::memory_order_acq_rel))
    {
        return EXCEPTION_CONTINUE_SEARCH;
    }

    if (g_crashDir[0] != L'\0')
    {
        (void)::CreateDirectoryW(g_crashDir, nullptr);

        SYSTEMTIME st{};
        ::GetLocalTime(&st);

        wchar_t dumpPath[kCrashDirCap + 64]{};
        if (SUCCEEDED(::StringCchPrintfW(dumpPath, ARRAYSIZE(dumpPath),
                                         L"%s\\Ipotyva-%04u%02u%02u-%02u%02u%02u-%lu.dmp", g_crashDir,
                                         st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond,
                                         ::GetCurrentProcessId())))
        {
            const HMODULE dbghelp =
                ::LoadLibraryExW(L"dbghelp.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            if (dbghelp)
            {
                const auto writeDump =
                    reinterpret_cast<FnMiniDumpWriteDump>(::GetProcAddress(dbghelp, "MiniDumpWriteDump"));
                if (writeDump)
                {
                    const HANDLE file = ::CreateFileW(dumpPath, GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                                                      CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
                    if (file != INVALID_HANDLE_VALUE)
                    {
                        MINIDUMP_EXCEPTION_INFORMATION mei{};
                        mei.ThreadId = ::GetCurrentThreadId();
                        mei.ExceptionPointers = exceptionInfo;
                        mei.ClientPointers = FALSE;

                        const auto dumpType = static_cast<MINIDUMP_TYPE>(
                            MiniDumpNormal | MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules);
                        (void)writeDump(::GetCurrentProcess(), ::GetCurrentProcessId(), file, dumpType,
                                        exceptionInfo ? &mei : nullptr, nullptr, nullptr);
                        ::CloseHandle(file);
                    }
                }
                ::FreeLibrary(dbghelp);
            }
        }
    }

    // Non-blocking flush/close so the SEH handler can never deadlock on g_logLock.
    TryShutdownFileLoggingOnCrash();
    return EXCEPTION_CONTINUE_SEARCH;
}

std::wstring BuildSessionMarkerPath(std::wstring_view appDataDir)
{
    if (appDataDir.empty())
    {
        return {};
    }
    std::wstring path(appDataDir);
    while (!path.empty() && (path.back() == L'\\' || path.back() == L'/'))
    {
        path.pop_back();
    }
    path += L"\\.desktop_active";
    return path;
}

} // namespace

void PruneOldCrashDumps(std::wstring_view crashDir, std::size_t maxDumps) noexcept
{
    if (crashDir.empty())
    {
        return;
    }

    try
    {
        std::wstring dir(crashDir);
        while (!dir.empty() && (dir.back() == L'\\' || dir.back() == L'/'))
        {
            dir.pop_back();
        }
        const std::wstring pattern = dir + L"\\Ipotyva-*.dmp";

        struct DumpEntry
        {
            std::wstring fullPath;
            std::uint64_t writeTime = 0;
        };

        std::vector<DumpEntry> dumps;
        WIN32_FIND_DATAW fd{};
        const HANDLE find = ::FindFirstFileW(pattern.c_str(), &fd);
        if (find == INVALID_HANDLE_VALUE)
        {
            return;
        }
        do
        {
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0)
            {
                const std::uint64_t t = (static_cast<std::uint64_t>(fd.ftLastWriteTime.dwHighDateTime) << 32) |
                                        fd.ftLastWriteTime.dwLowDateTime;
                dumps.push_back({dir + L"\\" + fd.cFileName, t});
            }
        } while (::FindNextFileW(find, &fd));
        ::FindClose(find);

        if (dumps.size() <= maxDumps)
        {
            return;
        }

        // Sort newest first (tie-break by descending filename timestamp).
        std::sort(dumps.begin(), dumps.end(), [](const DumpEntry& a, const DumpEntry& b) noexcept {
            if (a.writeTime != b.writeTime)
            {
                return a.writeTime > b.writeTime;
            }
            return a.fullPath > b.fullPath;
        });

        for (std::size_t i = maxDumps; i < dumps.size(); ++i)
        {
            (void)::DeleteFileW(dumps[i].fullPath.c_str());
        }
    }
    catch (...)
    {
    }
}

void InstallCrashHandler(std::wstring_view crashDir, std::size_t maxDumps) noexcept
{
    if (crashDir.empty() || crashDir.size() >= (kCrashDirCap - 64))
    {
        return;
    }

    (void)::StringCchCopyNW(g_crashDir, ARRAYSIZE(g_crashDir), crashDir.data(), crashDir.size());
    std::size_t len = 0;
    if (SUCCEEDED(::StringCchLengthW(g_crashDir, ARRAYSIZE(g_crashDir), &len)))
    {
        while (len > 0 && (g_crashDir[len - 1] == L'\\' || g_crashDir[len - 1] == L'/'))
        {
            g_crashDir[--len] = L'\0';
        }
    }

    (void)::CreateDirectoryW(g_crashDir, nullptr);
    PruneOldCrashDumps(g_crashDir, maxDumps);
    (void)::SetUnhandledExceptionFilter(&UnhandledExceptionHandler);
}

bool CheckAndRecoverDirtyShutdown(std::wstring_view appDataDir) noexcept
{
    try
    {
        const std::wstring marker = BuildSessionMarkerPath(appDataDir);
        if (marker.empty())
        {
            return false;
        }
        const DWORD attrs = ::GetFileAttributesW(marker.c_str());
        if (attrs == INVALID_FILE_ATTRIBUTES)
        {
            return false;
        }

        (void)::DeleteFileW(marker.c_str());
        IPO_LOG_WARN(L"Detected unclean previous shutdown; refreshing desktop wallpaper host");
        // Repaint both Progman (Win11 24H2+ Raised Desktop) and classic top-level WorkerW
        // (Win10 / Win11 23H2) asynchronously (without RDW_UPDATENOW) so a hung Explorer never stalls boot.
        const desktop::DesktopSnapshot snap = desktop::CaptureDesktopSnapshot(/*triggerSplit=*/false);
        constexpr UINT kAsyncRedraw = RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN;
        if (snap.progman && ::IsWindow(snap.progman))
        {
            (void)::RedrawWindow(snap.progman, nullptr, nullptr, kAsyncRedraw);
        }
        if (snap.classicWorkerW && snap.classicWorkerW != snap.progman && ::IsWindow(snap.classicWorkerW))
        {
            (void)::RedrawWindow(snap.classicWorkerW, nullptr, nullptr, kAsyncRedraw);
        }
        return true;
    }
    catch (...)
    {
        return false;
    }
}

void MarkDesktopSessionActive(std::wstring_view appDataDir) noexcept
{
    try
    {
        const std::wstring marker = BuildSessionMarkerPath(appDataDir);
        if (marker.empty())
        {
            return;
        }
        util::UniqueFile file{::CreateFileW(marker.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                                            CREATE_ALWAYS, FILE_ATTRIBUTE_HIDDEN, nullptr)};
        if (file)
        {
            const DWORD pid = ::GetCurrentProcessId();
            DWORD written = 0;
            (void)::WriteFile(file.Get(), &pid, sizeof(pid), &written, nullptr);
        }
    }
    catch (...)
    {
    }
}

void ClearDesktopSessionActive(std::wstring_view appDataDir) noexcept
{
    try
    {
        const std::wstring marker = BuildSessionMarkerPath(appDataDir);
        if (!marker.empty())
        {
            (void)::DeleteFileW(marker.c_str());
        }
    }
    catch (...)
    {
    }
}

} // namespace ipotyva::diag
