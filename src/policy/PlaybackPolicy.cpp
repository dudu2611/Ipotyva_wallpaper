// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#include "policy/PlaybackPolicy.h"

#include "diag/Log.h"

#include <dwmapi.h>
#include <shellapi.h>
#include <wtsapi32.h>

#include <cstring>
#include <vector>

namespace ipotyva::policy
{
namespace
{

// Separate timer ID range from App's timers (1, 2).
constexpr UINT_PTR kTimerFullscreenRecheck = 101;
constexpr UINT_PTR kTimerOcclusionDebounce = 102;
constexpr UINT kFullscreenRecheckMs = 300;
constexpr UINT kOcclusionDebounceMs = 120;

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

bool PopulateWindowProbe(HWND hwnd, wchar_t* classBuf, std::size_t classCap, WindowProbe& probe,
                         HMONITOR& outMonitor) noexcept
{
    probe = {};
    outMonitor = nullptr;
    if (!hwnd || !::IsWindow(hwnd))
    {
        return false;
    }

    probe.visible = ::IsWindowVisible(hwnd) != FALSE;
    probe.minimized = ::IsIconic(hwnd) != FALSE;
    if (!probe.visible || probe.minimized)
    {
        return false;
    }

    DWORD pid = 0;
    ::GetWindowThreadProcessId(hwnd, &pid);
    probe.isOwnProcess = (pid == ::GetCurrentProcessId());
    if (probe.isOwnProcess)
    {
        return false;
    }

    DWORD cloaked = 0;
    if (SUCCEEDED(::DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))))
    {
        probe.cloaked = (cloaked != 0);
    }
    if (probe.cloaked)
    {
        return false;
    }

    const int classLen = ::GetClassNameW(hwnd, classBuf, static_cast<int>(classCap));
    probe.className = (classLen > 0) ? std::wstring_view(classBuf, static_cast<std::size_t>(classLen))
                                     : std::wstring_view{};

    probe.style = ::GetWindowLongPtrW(hwnd, GWL_STYLE);
    probe.exStyle = ::GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    probe.zoomed = ::IsZoomed(hwnd) != FALSE;

    if ((probe.exStyle & WS_EX_LAYERED) != 0)
    {
        BYTE alpha = 255;
        DWORD flags = 0;
        if (::GetLayeredWindowAttributes(hwnd, nullptr, &alpha, &flags) && (flags & LWA_ALPHA) != 0 &&
            alpha < 250)
        {
            probe.translucent = true;
        }
    }

    if (FAILED(::DwmGetWindowAttribute(hwnd, DWMWA_EXTENDED_FRAME_BOUNDS, &probe.windowRect,
                                       sizeof(probe.windowRect))))
    {
        if (!::GetWindowRect(hwnd, &probe.windowRect))
        {
            return false;
        }
    }

    const HMONITOR mon = ::MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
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
    probe.workArea = mi.rcWork;
    outMonitor = mon;
    return true;
}

bool ProbeForegroundFullscreen() noexcept
{
    const HWND fg = ::GetForegroundWindow();
    wchar_t classBuf[128]{};
    WindowProbe probe{};
    HMONITOR mon = nullptr;
    if (!PopulateWindowProbe(fg, classBuf, ARRAYSIZE(classBuf), probe, mon))
    {
        return false;
    }
    return IsFullscreenWindow(probe);
}

struct OcclusionContext
{
    std::vector<HMONITOR> monitors;
    std::vector<bool> occluded;
    std::size_t occludedCount = 0;
};

BOOL CALLBACK CollectMonitorProc(HMONITOR hMon, HDC, LPRECT, LPARAM lParam) noexcept
{
    auto* ctx = reinterpret_cast<OcclusionContext*>(lParam);
    try
    {
        ctx->monitors.push_back(hMon);
        ctx->occluded.push_back(false);
    }
    catch (...)
    {
        return FALSE;
    }
    return TRUE;
}

BOOL CALLBACK CheckMaximizedWindowProc(HWND hwnd, LPARAM lParam) noexcept
{
    auto* ctx = reinterpret_cast<OcclusionContext*>(lParam);
    wchar_t classBuf[128]{};
    WindowProbe probe{};
    HMONITOR mon = nullptr;
    if (!PopulateWindowProbe(hwnd, classBuf, ARRAYSIZE(classBuf), probe, mon))
    {
        return TRUE;
    }

    if (IsMaximizedWindow(probe) || IsFullscreenWindow(probe))
    {
        for (std::size_t i = 0; i < ctx->monitors.size(); ++i)
        {
            if (ctx->monitors[i] == mon)
            {
                if (!ctx->occluded[i])
                {
                    ctx->occluded[i] = true;
                    ++ctx->occludedCount;
                }
                break;
            }
        }
        if (ctx->occludedCount >= ctx->monitors.size())
        {
            return FALSE; // All active monitors are fully occluded; stop early.
        }
    }
    return TRUE;
}

bool ProbeAllMonitorsMaximizedOccluded() noexcept
{
    OcclusionContext ctx{};
    (void)::EnumDisplayMonitors(nullptr, nullptr, &CollectMonitorProc, reinterpret_cast<LPARAM>(&ctx));
    if (ctx.monitors.empty())
    {
        return false;
    }
    (void)::EnumWindows(&CheckMaximizedWindowProc, reinterpret_cast<LPARAM>(&ctx));
    return ctx.occludedCount >= ctx.monitors.size();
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

    // 4) Low-noise out-of-context WinEvent hooks (zero DLL injection).
    // EVENT_OBJECT_LOCATIONCHANGE catches titlebar Maximize/Restore (SC_MAXIMIZE/SC_RESTORE)
    // and is pre-filtered in 3 instructions to top-level OBJID_WINDOW changes + 120 ms debounce.
    constexpr DWORD kHookFlags = WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS;
    hookForeground_.Reset(::SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr,
                                            &PlaybackPolicy::WinEventProc, 0, 0, kHookFlags));
    hookMinimize_.Reset(::SetWinEventHook(EVENT_SYSTEM_MINIMIZESTART, EVENT_SYSTEM_MINIMIZEEND, nullptr,
                                          &PlaybackPolicy::WinEventProc, 0, 0, kHookFlags));
    hookMoveSizeEnd_.Reset(::SetWinEventHook(EVENT_SYSTEM_MOVESIZEEND, EVENT_SYSTEM_MOVESIZEEND, nullptr,
                                             &PlaybackPolicy::WinEventProc, 0, 0, kHookFlags));
    hookLocationChange_.Reset(::SetWinEventHook(EVENT_OBJECT_LOCATIONCHANGE, EVENT_OBJECT_LOCATIONCHANGE,
                                                nullptr, &PlaybackPolicy::WinEventProc, 0, 0, kHookFlags));

    RefreshPowerAndRemoteState();
    RefreshWindowOcclusionState();

    IPO_LOG_INFO(L"PlaybackPolicy initialized (initial pause reason: %s, battery=%d, saver=%d, rdp=%d, fs=%d, max=%d)",
                 PauseReasonName(activeReason_), signals_.onBattery ? 1 : 0, signals_.batterySaver ? 1 : 0,
                 signals_.remoteSession ? 1 : 0, signals_.fullscreenApp ? 1 : 0,
                 signals_.maximizedApp ? 1 : 0);
}

void PlaybackPolicy::Shutdown() noexcept
{
    if (g_activePolicy == this)
    {
        g_activePolicy = nullptr;
    }

    hookLocationChange_.Reset();
    hookMoveSizeEnd_.Reset();
    hookMinimize_.Reset();
    hookForeground_.Reset();

    displayStateNotify_.Reset();
    powerSourceNotify_.Reset();
    powerSavingNotify_.Reset();

    if (hostHwnd_ && ::IsWindow(hostHwnd_))
    {
        ::KillTimer(hostHwnd_, kTimerFullscreenRecheck);
        ::KillTimer(hostHwnd_, kTimerOcclusionDebounce);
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
            RefreshWindowOcclusionState();
            ScheduleFullscreenRecheck();
            return true;

        case HSHELL_WINDOWACTIVATED:
        case HSHELL_WINDOWDESTROYED:
        case HSHELL_WINDOWREPLACED:
        case HSHELL_ENDTASK:
            RefreshWindowOcclusionState();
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
            RefreshWindowOcclusionState();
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
            RefreshWindowOcclusionState();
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
            RefreshWindowOcclusionState();
            return true;
        }
        if (wParam == kTimerOcclusionDebounce)
        {
            ::KillTimer(hwnd, kTimerOcclusionDebounce);
            RefreshWindowOcclusionState();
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
    RefreshWindowOcclusionState();
}

void PlaybackPolicy::OnDisplayChanged() noexcept
{
    RefreshWindowOcclusionState();
}

void PlaybackPolicy::SetConfig(const PolicyConfig& config) noexcept
{
    config_ = config;
    RefreshWindowOcclusionState();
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

void PlaybackPolicy::RefreshWindowOcclusionState() noexcept
{
    signals_.fullscreenApp = QueryShellNotificationFullscreen() || ProbeForegroundFullscreen();
    if (config_.pauseOnMaximized && !signals_.fullscreenApp)
    {
        signals_.maximizedApp = ProbeAllMonitorsMaximizedOccluded();
    }
    else
    {
        signals_.maximizedApp = false;
    }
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

void PlaybackPolicy::ScheduleOcclusionDebounce() noexcept
{
    if (hostHwnd_ && ::IsWindow(hostHwnd_))
    {
        // Coalesces window drag / maximize / restore location events into a single evaluation.
        ::SetTimer(hostHwnd_, kTimerOcclusionDebounce, kOcclusionDebounceMs, nullptr);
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

void CALLBACK PlaybackPolicy::WinEventProc(HWINEVENTHOOK, DWORD event, HWND hwnd, LONG idObject,
                                           LONG idChild, DWORD, DWORD) noexcept
{
    if (!g_activePolicy)
    {
        return;
    }
    if (event == EVENT_OBJECT_LOCATIONCHANGE)
    {
        if (idObject != OBJID_WINDOW || idChild != CHILDID_SELF || !hwnd)
        {
            return;
        }
        if (!g_activePolicy->config_.pauseOnMaximized)
        {
            return;
        }
        if (!::IsWindowVisible(hwnd) || (::GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_CHILD) != 0)
        {
            return;
        }
        g_activePolicy->ScheduleOcclusionDebounce();
        return;
    }
    if (idObject != OBJID_WINDOW && event != EVENT_SYSTEM_FOREGROUND)
    {
        return;
    }
    g_activePolicy->RefreshWindowOcclusionState();
    if (event == EVENT_SYSTEM_FOREGROUND)
    {
        g_activePolicy->ScheduleFullscreenRecheck();
    }
}

} // namespace ipotyva::policy
