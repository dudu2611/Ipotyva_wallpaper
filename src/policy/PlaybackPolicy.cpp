// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#include "policy/PlaybackPolicy.h"

#include "diag/Log.h"

#include <dwmapi.h>
#include <shellapi.h>
#include <wtsapi32.h>

#include <cstring>

namespace ipotyva::policy
{
namespace
{

// Separate timer ID range from App's timers (1, 2).
constexpr UINT_PTR kTimerFullscreenRecheck = 101;
constexpr UINT kFullscreenRecheckMs = 300;

// UI-thread singleton pointer for WINEVENTPROC (which carries no user-data parameter).
PlaybackPolicy* g_activePolicy = nullptr;

bool QueryShellNotificationFullscreen() noexcept
{
    QUERY_USER_NOTIFICATION_STATE state = QUNS_ACCEPTS_NOTIFICATIONS;
    if (FAILED(::SHQueryUserNotificationState(&state)))
    {
        return false;
    }
    return state == QUNS_RUNNING_D3D_FULL_SCREEN || state == QUNS_BUSY ||
           state == QUNS_PRESENTATION_MODE || state == QUNS_NOT_PRESENT;
}

bool ProbeForegroundFullscreen() noexcept
{
    const HWND fg = ::GetForegroundWindow();
    if (!fg || !::IsWindow(fg))
    {
        return false;
    }

    WindowProbe probe{};
    probe.visible = ::IsWindowVisible(fg) != FALSE;
    probe.minimized = ::IsIconic(fg) != FALSE;
    if (!probe.visible || probe.minimized)
    {
        return false;
    }

    DWORD fgPid = 0;
    ::GetWindowThreadProcessId(fg, &fgPid);
    probe.isOwnProcess = (fgPid == ::GetCurrentProcessId());

    DWORD cloaked = 0;
    if (SUCCEEDED(::DwmGetWindowAttribute(fg, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))))
    {
        probe.cloaked = (cloaked != 0);
    }

    wchar_t classBuf[128]{};
    const int classLen = ::GetClassNameW(fg, classBuf, ARRAYSIZE(classBuf));
    probe.className = (classLen > 0) ? std::wstring_view(classBuf, static_cast<std::size_t>(classLen))
                                     : std::wstring_view{};

    probe.style = ::GetWindowLongPtrW(fg, GWL_STYLE);
    probe.exStyle = ::GetWindowLongPtrW(fg, GWL_EXSTYLE);

    if (FAILED(::DwmGetWindowAttribute(fg, DWMWA_EXTENDED_FRAME_BOUNDS, &probe.windowRect,
                                       sizeof(probe.windowRect))))
    {
        if (!::GetWindowRect(fg, &probe.windowRect))
        {
            return false;
        }
    }

    const HMONITOR mon = ::MonitorFromWindow(fg, MONITOR_DEFAULTTONEAREST);
    if (!mon)
    {
        return false;
    }
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!::GetMonitorInfoW(mon, &mi))
    {
        return false;
    }
    probe.monitorRect = mi.rcMonitor;

    return IsFullscreenWindow(probe);
}

} // namespace

PlaybackPolicy::~PlaybackPolicy()
{
    Shutdown();
}

void PlaybackPolicy::Initialize(HWND hostHwnd, const PolicyConfig& config, StateChangedCallback callback,
                                void* callbackContext) noexcept
{
    Shutdown();

    hostHwnd_ = hostHwnd;
    config_ = config;
    callback_ = callback;
    callbackContext_ = callbackContext;
    signals_ = {};
    activeReason_ = PauseReason::None;

    if (!hostHwnd_ || !::IsWindow(hostHwnd_))
    {
        return;
    }

    g_activePolicy = this;

    // 1) Session lock / unlock / remote console attach notifications.
    if (::WTSRegisterSessionNotification(hostHwnd_, NOTIFY_FOR_THIS_SESSION))
    {
        wtsRegistered_ = true;
    }
    else
    {
        IPO_LOG_WARN(L"WTSRegisterSessionNotification failed (error %lu)", ::GetLastError());
    }

    // 2) Power notifications: display power state, AC/DC source, Windows Energy/Battery Saver.
    displayStateNotify_.Reset(
        ::RegisterPowerSettingNotification(hostHwnd_, &GUID_CONSOLE_DISPLAY_STATE, DEVICE_NOTIFY_WINDOW_HANDLE));
    powerSourceNotify_.Reset(
        ::RegisterPowerSettingNotification(hostHwnd_, &GUID_ACDC_POWER_SOURCE, DEVICE_NOTIFY_WINDOW_HANDLE));
    powerSavingNotify_.Reset(
        ::RegisterPowerSettingNotification(hostHwnd_, &GUID_POWER_SAVING_STATUS, DEVICE_NOTIFY_WINDOW_HANDLE));

    // 3) ShellHook: fires HSHELL_RUDEAPPACTIVATED on F11 / YouTube / D3D / borderless fullscreen.
    msgShellHook_ = ::RegisterWindowMessageW(L"SHELLHOOK");
    if (::RegisterShellHookWindow(hostHwnd_))
    {
        shellHookRegistered_ = true;
        if (msgShellHook_ != 0)
        {
            (void)::ChangeWindowMessageFilterEx(hostHwnd_, msgShellHook_, MSGFLT_ALLOW, nullptr);
        }
    }
    else
    {
        IPO_LOG_WARN(L"RegisterShellHookWindow failed (error %lu)", ::GetLastError());
    }

    // 4) Low-noise out-of-context WinEvent hooks (zero DLL injection, zero mouse/scroll traffic).
    constexpr DWORD kHookFlags = WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS;
    hookForeground_.Reset(::SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr,
                                            &PlaybackPolicy::WinEventProc, 0, 0, kHookFlags));
    hookMinimize_.Reset(::SetWinEventHook(EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND, nullptr,
                                          &PlaybackPolicy::WinEventProc, 0, 0, kHookFlags));
    hookMoveSizeEnd_.Reset(::SetWinEventHook(EVENT_SYSTEM_MOVESIZEEND, EVENT_SYSTEM_MOVESIZEEND, nullptr,
                                             &PlaybackPolicy::WinEventProc, 0, 0, kHookFlags));

    RefreshPowerAndRemoteState();
    RefreshFullscreenState();

    IPO_LOG_INFO(L"PlaybackPolicy initialized (initial pause reason: %s, battery=%d, saver=%d, rdp=%d, fs=%d)",
                 PauseReasonName(activeReason_), signals_.onBattery ? 1 : 0, signals_.batterySaver ? 1 : 0,
                 signals_.remoteSession ? 1 : 0, signals_.fullscreenApp ? 1 : 0);
}

void PlaybackPolicy::Shutdown() noexcept
{
    if (g_activePolicy == this)
    {
        g_activePolicy = nullptr;
    }

    hookMoveSizeEnd_.Reset();
    hookMinimize_.Reset();
    hookForeground_.Reset();

    displayStateNotify_.Reset();
    powerSourceNotify_.Reset();
    powerSavingNotify_.Reset();

    if (hostHwnd_ && ::IsWindow(hostHwnd_))
    {
        ::KillTimer(hostHwnd_, kTimerFullscreenRecheck);
        if (shellHookRegistered_)
        {
            (void)::DeregisterShellHookWindow(hostHwnd_);
        }
        if (wtsRegistered_)
        {
            (void)::WTSUnRegisterSessionNotification(hostHwnd_);
        }
    }

    shellHookRegistered_ = false;
    wtsRegistered_ = false;
    hostHwnd_ = nullptr;
    callback_ = nullptr;
    callbackContext_ = nullptr;
}

bool PlaybackPolicy::HandleWindowMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) noexcept
{
    if (msg == msgShellHook_ && msgShellHook_ != 0)
    {
        switch (wParam)
        {
        case HSHELL_RUDEAPPACTIVATED:
            RefreshFullscreenState();
            ScheduleFullscreenRecheck();
            return true;

        case HSHELL_WINDOWACTIVATED:
        case HSHELL_WINDOWDESTROYED:
        case HSHELL_WINDOWREPLACED:
        case HSHELL_ENDTASK:
            RefreshFullscreenState();
            ScheduleFullscreenRecheck();
            return true;

        default:
            return false;
        }
    }

    switch (msg)
    {
    case WM_WTSSESSION_CHANGE:
        switch (wParam)
        {
        case WTS_SESSION_LOCK:
        case WTS_CONSOLE_DISCONNECT:
        case WTS_REMOTE_DISCONNECT:
            signals_.sessionLocked = true;
            ReevaluateAndNotify();
            return true;

        case WTS_SESSION_UNLOCK:
        case WTS_CONSOLE_CONNECT:
        case WTS_REMOTE_CONNECT:
            signals_.sessionLocked = false;
            signals_.remoteSession = (::GetSystemMetrics(SM_REMOTESESSION) != 0);
            RefreshFullscreenState();
            return true;

        default:
            return false;
        }

    case WM_POWERBROADCAST:
        switch (wParam)
        {
        case PBT_APMSUSPEND:
            signals_.systemSuspended = true;
            ReevaluateAndNotify();
            return true;

        case PBT_APMRESUMEAUTOMATIC:
        case PBT_APMRESUMESUSPEND:
            signals_.systemSuspended = false;
            RefreshPowerAndRemoteState();
            RefreshFullscreenState();
            return true;

        case PBT_APMPOWERSTATUSCHANGE:
            RefreshPowerAndRemoteState();
            ReevaluateAndNotify();
            return true;

        case PBT_POWERSETTINGCHANGE:
        {
            const auto* ps = reinterpret_cast<const POWERBROADCAST_SETTING*>(lParam);
            if (!ps || ps->DataLength < sizeof(DWORD))
            {
                return true;
            }
            DWORD value = 0;
            std::memcpy(&value, ps->Data, sizeof(value));

            if (::IsEqualGUID(ps->PowerSetting, GUID_CONSOLE_DISPLAY_STATE))
            {
                // 0 = off, 1 = on, 2 = dimmed.
                signals_.displayOff = (value == 0);
                ReevaluateAndNotify();
            }
            else if (::IsEqualGUID(ps->PowerSetting, GUID_ACDC_POWER_SOURCE))
            {
                // PoAc (0) = plugged in; PoDc (1) / PoHot (2) = battery / UPS.
                signals_.onBattery = (value != PoAc);
                ReevaluateAndNotify();
            }
            else if (::IsEqualGUID(ps->PowerSetting, GUID_POWER_SAVING_STATUS))
            {
                signals_.batterySaver = (value != 0);
                ReevaluateAndNotify();
            }
            return true;
        }

        default:
            return false;
        }

    case WM_TIMER:
        if (wParam == kTimerFullscreenRecheck)
        {
            ::KillTimer(hwnd, kTimerFullscreenRecheck);
            RefreshFullscreenState();
            return true;
        }
        return false;

    default:
        return false;
    }
}

void PlaybackPolicy::OnExplorerRestarted() noexcept
{
    if (!hostHwnd_ || !::IsWindow(hostHwnd_))
    {
        return;
    }
    if (shellHookRegistered_)
    {
        (void)::DeregisterShellHookWindow(hostHwnd_);
        shellHookRegistered_ = false;
    }
    if (::RegisterShellHookWindow(hostHwnd_))
    {
        shellHookRegistered_ = true;
    }
    RefreshFullscreenState();
}

void PlaybackPolicy::OnDisplayChanged() noexcept
{
    RefreshFullscreenState();
}

void PlaybackPolicy::SetConfig(const PolicyConfig& config) noexcept
{
    config_ = config;
    ReevaluateAndNotify();
}

void PlaybackPolicy::SetUserPaused(bool paused) noexcept
{
    if (signals_.userPaused != paused)
    {
        signals_.userPaused = paused;
        ReevaluateAndNotify();
    }
}

void PlaybackPolicy::ToggleUserPaused() noexcept
{
    SetUserPaused(!signals_.userPaused);
}

void PlaybackPolicy::RefreshPowerAndRemoteState() noexcept
{
    SYSTEM_POWER_STATUS sps{};
    if (::GetSystemPowerStatus(&sps))
    {
        // ACLineStatus: 0 = offline (battery), 1 = online (AC), 255 = unknown (assume AC).
        signals_.onBattery = (sps.ACLineStatus == 0);
        signals_.batterySaver = (sps.SystemStatusFlag == 1);
    }
    signals_.remoteSession = (::GetSystemMetrics(SM_REMOTESESSION) != 0);
}

void PlaybackPolicy::RefreshFullscreenState() noexcept
{
    signals_.fullscreenApp = QueryShellNotificationFullscreen() || ProbeForegroundFullscreen();
    ReevaluateAndNotify();
}

void PlaybackPolicy::ScheduleFullscreenRecheck() noexcept
{
    if (hostHwnd_ && ::IsWindow(hostHwnd_))
    {
        // Single one-shot recheck for games that enter borderless fullscreen ~200 ms after focus.
        ::SetTimer(hostHwnd_, kTimerFullscreenRecheck, kFullscreenRecheckMs, nullptr);
    }
}

void PlaybackPolicy::ReevaluateAndNotify() noexcept
{
    const PauseReason next = EvaluatePlaybackPolicy(config_, signals_);
    if (next == activeReason_)
    {
        return;
    }

    const PauseReason prev = activeReason_;
    activeReason_ = next;

    if (next == PauseReason::None)
    {
        IPO_LOG_INFO(L"Playback resumed (cleared: %s)", PauseReasonName(prev));
    }
    else
    {
        IPO_LOG_INFO(L"Playback paused (reason: %s)", PauseReasonName(next));
    }

    if (callback_)
    {
        callback_(callbackContext_, next);
    }
}

void CALLBACK PlaybackPolicy::WinEventProc(HWINEVENTHOOK, DWORD event, HWND, LONG idObject, LONG, DWORD,
                                           DWORD) noexcept
{
    if (!g_activePolicy)
    {
        return;
    }
    if (idObject != OBJID_WINDOW && event != EVENT_SYSTEM_FOREGROUND)
    {
        return;
    }
    g_activePolicy->RefreshFullscreenState();
    if (event == EVENT_SYSTEM_FOREGROUND)
    {
        g_activePolicy->ScheduleFullscreenRecheck();
    }
}

} // namespace ipotyva::policy
