// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#include "TestFramework.h"

#include "diag/CrashHandler.h"
#include "diag/Log.h"
#include "util/UniqueHandle.h"

#include <windows.h>

#include <cstdint>
#include <cstring>
#include <cwchar>
#include <string>

namespace
{

std::wstring CreateTempTestDir(const wchar_t* tag)
{
    wchar_t base[MAX_PATH]{};
    (void)::GetTempPathW(ARRAYSIZE(base), base);
    std::wstring dir = std::wstring(base) + L"ipotyva_test_" + tag + L"_" +
                       std::to_wstring(::GetCurrentProcessId());
    (void)::CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

bool FileExists(const std::wstring& path) noexcept
{
    const DWORD attrs = ::GetFileAttributesW(path.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

void TouchFile(const std::wstring& path, const char* content, std::uint64_t fileTime100ns = 0)
{
    ipotyva::util::UniqueFile f{::CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                              FILE_ATTRIBUTE_NORMAL, nullptr)};
    if (f)
    {
        if (content)
        {
            DWORD written = 0;
            (void)::WriteFile(f.Get(), content, static_cast<DWORD>(std::strlen(content)), &written, nullptr);
        }
        if (fileTime100ns != 0)
        {
            FILETIME ft{};
            ft.dwLowDateTime = static_cast<DWORD>(fileTime100ns & 0xFFFFFFFFULL);
            ft.dwHighDateTime = static_cast<DWORD>(fileTime100ns >> 32);
            (void)::SetFileTime(f.Get(), &ft, &ft, &ft);
        }
    }
}

std::uint64_t FileSizeBytes(const std::wstring& path) noexcept
{
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!::GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &fad))
    {
        return 0;
    }
    return (static_cast<std::uint64_t>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;
}

void CleanupDir(const std::wstring& dir)
{
    const std::wstring pattern = dir + L"\\*";
    WIN32_FIND_DATAW fd{};
    const HANDLE find = ::FindFirstFileW(pattern.c_str(), &fd);
    if (find != INVALID_HANDLE_VALUE)
    {
        do
        {
            if (std::wcscmp(fd.cFileName, L".") != 0 && std::wcscmp(fd.cFileName, L"..") != 0)
            {
                (void)::DeleteFileW((dir + L"\\" + fd.cFileName).c_str());
            }
        } while (::FindNextFileW(find, &fd));
        ::FindClose(find);
    }
    (void)::RemoveDirectoryW(dir.c_str());
}

} // namespace

IPO_TEST(Diagnostics_RotatingFileLoggerCapsAndRotates)
{
    const std::wstring dir = CreateTempTestDir(L"logrot");
    CleanupDir(dir);
    (void)::CreateDirectoryW(dir.c_str(), nullptr);

    IPO_CHECK(ipotyva::diag::InitializeFileLogging(dir, /*maxFileBytes=*/1024));
    for (int i = 0; i < 60; ++i)
    {
        IPO_LOG_INFO(L"Rotating log test entry #%03d - padding text for deterministic rotation", i);
    }
    ipotyva::diag::ShutdownFileLogging();

    IPO_CHECK(FileExists(dir + L"\\ipotyva.log"));
    IPO_CHECK(FileExists(dir + L"\\ipotyva.log.1"));
    IPO_CHECK(FileExists(dir + L"\\ipotyva.log.2"));
    IPO_CHECK(!FileExists(dir + L"\\ipotyva.log.3"));

    // Verify each retained log file is non-empty and strictly bounded by maxFileBytes.
    IPO_CHECK(FileSizeBytes(dir + L"\\ipotyva.log") > 0 && FileSizeBytes(dir + L"\\ipotyva.log") <= 1024);
    IPO_CHECK(FileSizeBytes(dir + L"\\ipotyva.log.1") > 0 && FileSizeBytes(dir + L"\\ipotyva.log.1") <= 1024);
    IPO_CHECK(FileSizeBytes(dir + L"\\ipotyva.log.2") > 0 && FileSizeBytes(dir + L"\\ipotyva.log.2") <= 1024);

    CleanupDir(dir);
}

IPO_TEST(Diagnostics_CrashDumpPruningKeepsNewestOnly)
{
    const std::wstring dir = CreateTempTestDir(L"crashprune");
    CleanupDir(dir);
    (void)::CreateDirectoryW(dir.c_str(), nullptr);

    // Create 6 dummy dumps with explicit strictly increasing timestamps (1 = oldest, 6 = newest).
    constexpr std::uint64_t kBaseTime = 133800000000000000ULL;
    for (int i = 1; i <= 6; ++i)
    {
        const std::wstring p = dir + L"\\Ipotyva-20261219-12000" + std::to_wstring(i) + L"-100.dmp";
        TouchFile(p, "MDMP", kBaseTime + static_cast<std::uint64_t>(i) * 10'000'000ULL);
    }
    // Non-matching files must never be touched by PruneOldCrashDumps.
    const std::wstring unrelated = dir + L"\\notes.txt";
    TouchFile(unrelated, "keep");

    ipotyva::diag::PruneOldCrashDumps(dir, /*maxDumps=*/3);

    IPO_CHECK(FileExists(unrelated));
    // Oldest dumps (1..3) must be deleted; newest dumps (4..6) must be kept.
    for (int i = 1; i <= 3; ++i)
    {
        const std::wstring p = dir + L"\\Ipotyva-20261219-12000" + std::to_wstring(i) + L"-100.dmp";
        IPO_CHECK(!FileExists(p));
    }
    for (int i = 4; i <= 6; ++i)
    {
        const std::wstring p = dir + L"\\Ipotyva-20261219-12000" + std::to_wstring(i) + L"-100.dmp";
        IPO_CHECK(FileExists(p));
    }

    CleanupDir(dir);
}

IPO_TEST(Diagnostics_DirtyShutdownMarkerLifecycle)
{
    const std::wstring dir = CreateTempTestDir(L"dirty");
    CleanupDir(dir);
    (void)::CreateDirectoryW(dir.c_str(), nullptr);

    IPO_CHECK(!ipotyva::diag::CheckAndRecoverDirtyShutdown(dir));

    ipotyva::diag::MarkDesktopSessionActive(dir);
    IPO_CHECK(FileExists(dir + L"\\.desktop_active"));

    // Simulate next launch after unclean shutdown: marker is detected and cleaned up.
    IPO_CHECK(ipotyva::diag::CheckAndRecoverDirtyShutdown(dir));
    IPO_CHECK(!FileExists(dir + L"\\.desktop_active"));

    // Clean shutdown path removes marker before exit.
    ipotyva::diag::MarkDesktopSessionActive(dir);
    ipotyva::diag::ClearDesktopSessionActive(dir);
    IPO_CHECK(!ipotyva::diag::CheckAndRecoverDirtyShutdown(dir));

    CleanupDir(dir);
}
