// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
//
// Shared identifiers. Changing any of these breaks single-instance detection between versions.
#pragma once

#include <windows.h>

namespace ipotyva::core
{

// Per-session mutex ("Local\") => one instance per logged-on user session.
inline constexpr wchar_t kSingleInstanceMutex[] = L"Local\\Ipotyva.SingleInstance.{7C3B2E4A-9F1D-4E6B-A8C5-2D0F7B91E364}";
inline constexpr wchar_t kHostWindowClass[] = L"Ipotyva.HostWindow.{7C3B2E4A-9F1D-4E6B-A8C5-2D0F7B91E364}";
inline constexpr wchar_t kWallpaperSurfaceClass[] =
    L"Ipotyva.WallpaperSurface.{7C3B2E4A-9F1D-4E6B-A8C5-2D0F7B91E364}";
inline constexpr wchar_t kAppName[] = L"Ipotyva";

// Private window messages
inline constexpr UINT kMsgActivateExisting = WM_APP + 1; // second instance asks us to show settings
inline constexpr UINT kMsgDesktopDetached = WM_APP + 2;  // wallpaper surface was destroyed unexpectedly (e.g. Explorer died)
inline constexpr UINT kMsgTogglePause = WM_APP + 3;      // toggle manual pause state
inline constexpr UINT kMsgTrayIcon = WM_APP + 4;         // Shell_NotifyIconW callback
inline constexpr UINT kMsgMediaState = WM_APP + 5;       // render thread notifies Ready / Error / MissingMediaPack

} // namespace ipotyva::core
