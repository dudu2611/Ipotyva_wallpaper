// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
//
// Ipotyva - lightweight video wallpaper for Windows 10/11.
//
// This program is free software: you can redistribute it and/or modify it under the terms of
// the GNU General Public License as published by the Free Software Foundation, either version 3
// of the License, or (at your option) any later version. See LICENSE.
#include "core/App.h"
#include "core/SingleInstance.h"
#include "diag/Log.h"
#include "sys/Hardening.h"

#include <windows.h>
#include <objbase.h>

int WINAPI wWinMain(_In_ HINSTANCE instance, _In_opt_ HINSTANCE, _In_ PWSTR, _In_ int)
{
    // Must run before anything can load a DLL.
    ipotyva::sys::ApplyProcessHardening();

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

    int exitCode = 0;
    {
        ipotyva::core::App app;
        exitCode = app.Run(instance);
    }

    ::CoUninitialize();
    return exitCode;
}
