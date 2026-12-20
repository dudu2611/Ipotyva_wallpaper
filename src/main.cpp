// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
//
// Ipotyva - lightweight video wallpaper for Windows 10/11.
//
// This program is free software: you can redistribute it and/or modify it under the terms of
// the GNU General Public License as published by the Free Software Foundation, either version 3
// of the License, or (at your option) any later version. See LICENSE.
#include "config/Config.h"
#include "core/App.h"
#include "core/Identifiers.h"
#include "core/SingleInstance.h"
#include "desktop/DesktopTopology.h"
#include "diag/CrashHandler.h"
#include "diag/Log.h"
#include "display/MonitorManager.h"
#include "render/ScaleLayout.h"
#include "sys/Autostart.h"
#include "sys/Hardening.h"
#include "util/Text.h"
#include "util/UniqueHandle.h"

#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <strsafe.h>

#include <string_view>

namespace
{

struct LocalAllocTraits
{
    using Type = LPWSTR*;
    static Type Invalid() noexcept { return nullptr; }
    static void Close(_In_ Type ptr) noexcept { ::LocalFree(static_cast<HLOCAL>(ptr)); }
};

using UniqueArgv = ipotyva::util::UniqueResource<LocalAllocTraits>;

struct ParsedCli
{
    bool quit = false;
    bool probe = false;
    bool togglePause = false;
    bool removeAutostart = false;
    ipotyva::core::AppOptions appOptions{};
};

ParsedCli ParseCommandLine() noexcept
{
    ParsedCli cli{};
    int argc = 0;
    UniqueArgv argv{::CommandLineToArgvW(::GetCommandLineW(), &argc)};
    if (!argv || argc <= 1)
    {
        return cli;
    }

    for (int i = 1; i < argc; ++i)
    {
        const std::wstring_view arg = argv.Get()[i];
        if (arg == L"--quit")
        {
            cli.quit = true;
        }
        else if (arg == L"--probe")
        {
            cli.probe = true;
        }
        else if (arg == L"--toggle-pause")
        {
            cli.togglePause = true;
        }
        else if (arg == L"--remove-autostart")
        {
            cli.removeAutostart = true;
        }
        else if (arg == L"--minimized")
        {
            cli.appOptions.startMinimized = true;
        }
        else if (arg == L"--settings")
        {
            cli.appOptions.openSettingsOnStart = true;
        }
        else if (arg == L"--video" && (i + 1) < argc)
        {
            cli.appOptions.videoOverride = std::wstring(argv.Get()[++i]);
        }
        else if (arg == L"--scale" && (i + 1) < argc)
        {
            if (const auto parsed = ipotyva::render::ParseScaleMode(argv.Get()[++i]))
            {
                cli.appOptions.scaleOverride = *parsed;
            }
            else
            {
                IPO_LOG_WARN(L"Ignoring unknown --scale value (expected fill|fit|stretch|center)");
            }
        }
    }
    return cli;
}

void WriteProbeOutput(std::wstring_view text) noexcept
{
    HANDLE stdOut = ::GetStdHandle(STD_OUTPUT_HANDLE);
    bool attachedConsole = false;
    if (!stdOut || stdOut == INVALID_HANDLE_VALUE)
    {
        if (::AttachConsole(ATTACH_PARENT_PROCESS))
        {
            attachedConsole = true;
            stdOut = ::GetStdHandle(STD_OUTPUT_HANDLE);
        }
    }

    if (stdOut && stdOut != INVALID_HANDLE_VALUE)
    {
        DWORD mode = 0;
        if (::GetConsoleMode(stdOut, &mode))
        {
            DWORD written = 0;
            (void)::WriteConsoleW(stdOut, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
        }
        else if (const auto utf8 = ipotyva::util::WideToUtf8(text))
        {
            DWORD written = 0;
            (void)::WriteFile(stdOut, utf8->data(), static_cast<DWORD>(utf8->size()), &written, nullptr);
        }
    }

    if (attachedConsole)
    {
        ::FreeConsole();
    }
}

int RunProbe() noexcept
{
    const auto snapshot = ipotyva::desktop::CaptureDesktopSnapshot(/*triggerSplit=*/false);
    const auto target = ipotyva::desktop::ResolveAttachTarget(snapshot);

    IPO_LOG_INFO(L"Probe: topology=%s Progman=0x%p DefView=0x%p ProgmanWorkerW=0x%p ClassicWorkerW=0x%p",
                 ipotyva::desktop::TopologyName(target.kind), static_cast<void*>(snapshot.progman),
                 static_cast<void*>(snapshot.progmanDefView), static_cast<void*>(snapshot.progmanWorkerW),
                 static_cast<void*>(snapshot.classicWorkerW));

    wchar_t report[1024];
    if (SUCCEEDED(::StringCchPrintfW(
            report, ARRAYSIZE(report),
            L"Topology: %s\n"
            L"Progman: 0x%p (ex=0x%08llX)\n"
            L"Progman\\SHELLDLL_DefView: 0x%p (ex=0x%08llX)\n"
            L"Progman\\WorkerW: 0x%p\n"
            L"Classic DefViewParent: 0x%p, WorkerW: 0x%p\n"
            L"Attach target: parent=0x%p insertAfter=0x%p layered=%d\n"
            L"VirtualScreen: (%ld,%ld) %ldx%ld\n",
            ipotyva::desktop::TopologyName(target.kind), static_cast<void*>(snapshot.progman),
            static_cast<unsigned long long>(snapshot.progmanExStyle),
            static_cast<void*>(snapshot.progmanDefView),
            static_cast<unsigned long long>(snapshot.progmanDefViewExStyle),
            static_cast<void*>(snapshot.progmanWorkerW),
            static_cast<void*>(snapshot.classicDefViewParent),
            static_cast<void*>(snapshot.classicWorkerW), static_cast<void*>(target.parent),
            static_cast<void*>(target.insertAfter), target.needsLayeredChild ? 1 : 0,
            snapshot.virtualScreen.left, snapshot.virtualScreen.top,
            snapshot.virtualScreen.right - snapshot.virtualScreen.left,
            snapshot.virtualScreen.bottom - snapshot.virtualScreen.top)))
    {
        WriteProbeOutput(report);
    }

    const auto monitors = ipotyva::display::EnumerateMonitors();
    wchar_t monLine[256];
    if (SUCCEEDED(::StringCchPrintfW(monLine, ARRAYSIZE(monLine), L"Monitors (%zu):\n", monitors.size())))
    {
        WriteProbeOutput(monLine);
    }
    for (std::size_t i = 0; i < monitors.size(); ++i)
    {
        const auto& m = monitors[i];
        if (SUCCEEDED(::StringCchPrintfW(
                monLine, ARRAYSIZE(monLine),
                L"  [%zu] %s: (%ld,%ld)-(%ld,%ld) %ldx%ld DPI=%u (%u%%)%s\n", i, m.deviceName.c_str(),
                m.bounds.left, m.bounds.top, m.bounds.right, m.bounds.bottom, m.Width(), m.Height(), m.dpiX,
                m.ScalePercent(), m.isPrimary ? L" [primary]" : L"")))
        {
            WriteProbeOutput(monLine);
        }
    }
    return 0;
}

int SignalQuitExisting() noexcept
{
    if (const HWND existing = ::FindWindowW(ipotyva::core::kHostWindowClass, nullptr))
    {
        ::PostMessageW(existing, WM_CLOSE, 0, 0);
        return 0;
    }
    return 1;
}

int SignalTogglePauseExisting() noexcept
{
    if (const HWND existing = ::FindWindowW(ipotyva::core::kHostWindowClass, nullptr))
    {
        ::PostMessageW(existing, ipotyva::core::kMsgTogglePause, 0, 0);
        return 0;
    }
    return 1;
}

} // namespace

int WINAPI wWinMain(_In_ HINSTANCE instance, _In_opt_ HINSTANCE, _In_ PWSTR, _In_ int)
{
    // Must run before anything can load a DLL.
    ipotyva::sys::ApplyProcessHardening();

    const ParsedCli cli = ParseCommandLine();
    if (cli.quit)
    {
        return SignalQuitExisting();
    }
    if (cli.togglePause)
    {
        return SignalTogglePauseExisting();
    }
    if (cli.removeAutostart)
    {
        return ipotyva::sys::SetAutostartEnabled(false) ? 0 : 1;
    }
    if (cli.probe)
    {
        return RunProbe();
    }

    ipotyva::core::SingleInstance singleInstance;
    if (!singleInstance.Acquire())
    {
        ipotyva::core::SingleInstance::SignalExisting();
        return 0;
    }

    // STA on the UI thread: required by shell dialogs (IFileOpenDialog) and Shell_NotifyIcon.
    const HRESULT hr = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    if (FAILED(hr))
    {
        IPO_LOG_ERROR(L"CoInitializeEx failed (0x%08lX)", static_cast<unsigned long>(hr));
        return 1;
    }

    // Initialize rotating file logging and SEH MiniDump handler in %LOCALAPPDATA%\Ipotyva.
    const std::wstring appDataDir = ipotyva::config::GetAppDataDir();
    if (!appDataDir.empty())
    {
        (void)ipotyva::diag::InitializeFileLogging(appDataDir + L"\\logs");
        ipotyva::diag::InstallCrashHandler(appDataDir + L"\\crash");
    }
    ipotyva::diag::LogSystemBanner();

    int exitCode = 0;
    {
        ipotyva::core::App app;
        exitCode = app.Run(instance, cli.appOptions);
    }

    ipotyva::diag::ShutdownFileLogging();
    ::CoUninitialize();
    return exitCode;
}
