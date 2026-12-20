// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
//
// Pure playback-pause policy rules and fullscreen window classification.
// Separated from live Win32 hooks so every priority rule and false-positive filter
// can be exhaustively unit-tested.
#pragma once

#include <windows.h>

#include <string_view>

namespace ipotyva::policy
{

struct PolicyConfig
{
    bool pauseOnFullscreen = true;
    bool pauseOnMaximized = true;
    bool pauseOnBattery = true;
    bool pauseOnRemoteSession = true;
    // Session lock, display off, and system suspend always pause unconditionally.
};

struct SystemSignals
{
    bool userPaused = false;
    bool systemSuspended = false;
    bool sessionLocked = false;
    bool displayOff = false;
    bool remoteSession = false;
    bool onBattery = false;
    bool batterySaver = false;
    bool fullscreenApp = false;
    bool maximizedApp = false;
};

enum class PauseReason
{
    None,
    Manual,
    SystemSuspended,
    SessionLocked,
    DisplayOff,
    RemoteSession,
    BatteryOrPowerSaver,
    FullscreenApp,
    MaximizedApp,
};

struct WindowProbe
{
    RECT windowRect{};
    RECT monitorRect{};
    RECT workArea{};
    LONG_PTR style = 0;
    LONG_PTR exStyle = 0;
    bool visible = false;
    bool minimized = false;
    bool zoomed = false;
    bool cloaked = false;
    bool translucent = false;
    bool isOwnProcess = false;
    std::wstring_view className;
};

// Pure priority decision: returns PauseReason::None iff video playback should run.
[[nodiscard]] PauseReason EvaluatePlaybackPolicy(const PolicyConfig& config,
                                                 const SystemSignals& signals) noexcept;

// Returns true if className belongs to a Windows shell desktop/taskbar window that must
// never be mistaken for a fullscreen application.
[[nodiscard]] bool IsExcludedShellClass(std::wstring_view className) noexcept;

// Pure borderless/fullscreen classifier: filters out desktop, taskbar, cloaked UWP hosts,
// minimized windows, and click-through transparent overlays (e.g. GPU/Discord overlays).
[[nodiscard]] bool IsFullscreenWindow(const WindowProbe& probe) noexcept;

// Pure maximized/occluding-window classifier: returns true when an opaque application window
// covers the monitor's work area (e.g. maximized Chrome/Edge/VS Code), avoiding wasted GPU/VCN
// decode while the desktop wallpaper is completely hidden behind it.
[[nodiscard]] bool IsMaximizedWindow(const WindowProbe& probe) noexcept;

[[nodiscard]] const wchar_t* PauseReasonName(PauseReason reason) noexcept;

} // namespace ipotyva::policy
