// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#include "policy/PolicyRules.h"

namespace ipotyva::policy
{
namespace
{

// Allow a 2 px tolerance for borderless windows with subtle DWM frame rounding.
constexpr LONG kFullscreenTolerancePx = 2;
// Allow an 8 px tolerance for maximized windows with subtle DWM border/shadow insets.
constexpr LONG kMaximizedTolerancePx = 8;

bool IsEligibleAppWindow(const WindowProbe& probe) noexcept
{
    if (!probe.visible || probe.minimized || probe.cloaked || probe.isOwnProcess)
    {
        return false;
    }
    if (IsExcludedShellClass(probe.className))
    {
        return false;
    }

    // Ignore click-through transparent overlays (NVIDIA/AMD/Discord/Game Bar overlays).
    constexpr LONG_PTR kClickThroughOverlay = WS_EX_LAYERED | WS_EX_TRANSPARENT;
    if ((probe.exStyle & kClickThroughOverlay) == kClickThroughOverlay)
    {
        return false;
    }

    // Ignore tool windows unless they somehow cover the full monitor without WS_EX_NOACTIVATE.
    if ((probe.exStyle & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE)) == (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE))
    {
        return false;
    }
    return true;
}

} // namespace

PauseReason EvaluatePlaybackPolicy(const PolicyConfig& config, const SystemSignals& signals) noexcept
{
    if (signals.systemSuspended)
    {
        return PauseReason::SystemSuspended;
    }
    if (signals.sessionLocked)
    {
        return PauseReason::SessionLocked;
    }
    if (signals.displayOff)
    {
        return PauseReason::DisplayOff;
    }
    if (signals.userPaused)
    {
        return PauseReason::Manual;
    }
    if (config.pauseOnRemoteSession && signals.remoteSession)
    {
        return PauseReason::RemoteSession;
    }
    if (config.pauseOnBattery && (signals.onBattery || signals.batterySaver))
    {
        return PauseReason::BatteryOrPowerSaver;
    }
    if (config.pauseOnFullscreen && signals.fullscreenApp)
    {
        return PauseReason::FullscreenApp;
    }
    if (config.pauseOnMaximized && signals.maximizedApp)
    {
        return PauseReason::MaximizedApp;
    }
    return PauseReason::None;
}

bool IsExcludedShellClass(std::wstring_view className) noexcept
{
    return className == L"Progman" || className == L"WorkerW" || className == L"SHELLDLL_DefView" ||
           className == L"Shell_TrayWnd" || className == L"Shell_SecondaryTrayWnd" ||
           className == L"Windows.UI.Core.CoreWindow" || className == L"XamlExplorerHostIslandWindow" ||
           className == L"MultitaskingViewFrame";
}

bool IsFullscreenWindow(const WindowProbe& probe) noexcept
{
    if (!IsEligibleAppWindow(probe))
    {
        return false;
    }

    const LONG monW = probe.monitorRect.right - probe.monitorRect.left;
    const LONG monH = probe.monitorRect.bottom - probe.monitorRect.top;
    if (monW <= 0 || monH <= 0)
    {
        return false;
    }

    // Must cover the entire physical monitor rect (not merely the work area above the taskbar).
    const bool coversLeft = probe.windowRect.left <= (probe.monitorRect.left + kFullscreenTolerancePx);
    const bool coversTop = probe.windowRect.top <= (probe.monitorRect.top + kFullscreenTolerancePx);
    const bool coversRight = probe.windowRect.right >= (probe.monitorRect.right - kFullscreenTolerancePx);
    const bool coversBottom = probe.windowRect.bottom >= (probe.monitorRect.bottom - kFullscreenTolerancePx);
    return coversLeft && coversTop && coversRight && coversBottom;
}

bool IsMaximizedWindow(const WindowProbe& probe) noexcept
{
    if (!IsEligibleAppWindow(probe) || probe.translucent)
    {
        return false;
    }

    RECT target = probe.workArea;
    if ((target.right - target.left) <= 0 || (target.bottom - target.top) <= 0)
    {
        target = probe.monitorRect;
    }

    const LONG targetW = target.right - target.left;
    const LONG targetH = target.bottom - target.top;
    if (targetW <= 0 || targetH <= 0)
    {
        return false;
    }

    const LONG winW = probe.windowRect.right - probe.windowRect.left;
    const LONG winH = probe.windowRect.bottom - probe.windowRect.top;
    if (probe.zoomed && winW >= (targetW * 3) / 4 && winH >= (targetH * 3) / 4)
    {
        return true;
    }

    const bool coversLeft = probe.windowRect.left <= (target.left + kMaximizedTolerancePx);
    const bool coversTop = probe.windowRect.top <= (target.top + kMaximizedTolerancePx);
    const bool coversRight = probe.windowRect.right >= (target.right - kMaximizedTolerancePx);
    const bool coversBottom = probe.windowRect.bottom >= (target.bottom - kMaximizedTolerancePx);
    return coversLeft && coversTop && coversRight && coversBottom;
}

const wchar_t* PauseReasonName(PauseReason reason) noexcept
{
    switch (reason)
    {
    case PauseReason::None:
        return L"None";
    case PauseReason::Manual:
        return L"Manual";
    case PauseReason::SystemSuspended:
        return L"SystemSuspended";
    case PauseReason::SessionLocked:
        return L"SessionLocked";
    case PauseReason::DisplayOff:
        return L"DisplayOff";
    case PauseReason::RemoteSession:
        return L"RemoteSession";
    case PauseReason::BatteryOrPowerSaver:
        return L"BatteryOrPowerSaver";
    case PauseReason::FullscreenApp:
        return L"FullscreenApp";
    case PauseReason::MaximizedApp:
        return L"MaximizedApp";
    }
    return L"Unknown";
}

} // namespace ipotyva::policy
