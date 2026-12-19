// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#include "core/App.h"

#include "core/Identifiers.h"
#include "diag/Log.h"

#include <array>

namespace ipotyva::core
{
namespace
{

constexpr UINT_PTR kTimerReattach = 1;
constexpr UINT_PTR kTimerVerify = 2;
constexpr UINT kVerifyDebounceMs = 250;

// Bounded exponential backoff for Explorer startup / crash recovery (zero polling once attached).
constexpr std::array<UINT, 6> kReattachBackoffMs = {150, 300, 600, 1200, 2500, 5000};

} // namespace

int App::Run(HINSTANCE instance, const AppOptions& options) noexcept
{
    instance_ = instance;
    options_ = options;

    // Broadcast by Explorer every time the taskbar is (re)created, i.e. after explorer.exe restarts.
    msgTaskbarCreated_ = ::RegisterWindowMessageW(L"TaskbarCreated");

    if (!CreateHostWindow(instance))
    {
        return 1;
    }

    const bool hasVideo = !options_.videoPath.empty();
    desktopHost_.SetExternalRenderer(hasVideo);

    IPO_LOG_INFO(L"Ipotyva started (mode=%s)", hasVideo ? L"video" : L"m1-solid");

    playbackPolicy_.Initialize(hostWindow_.Get(), options_.policyConfig, &App::OnPolicyStateChanged, this);
    AttachDesktop();

    if (hasVideo)
    {
        if (videoRenderer_.Start(desktopHost_.ActiveSurfaces()))
        {
            videoRenderer_.SetScaleMode(options_.scaleMode);
            videoRenderer_.SetPaused(playbackPolicy_.ShouldPause());
            videoRenderer_.LoadVideo(options_.videoPath);
        }
        else
        {
            IPO_LOG_ERROR(L"Failed to start VideoRenderer");
        }
    }

    MSG msg{};
    for (;;)
    {
        const BOOL result = ::GetMessageW(&msg, nullptr, 0, 0);
        if (result == 0)
        {
            break; // WM_QUIT
        }
        if (result == -1)
        {
            IPO_LOG_ERROR(L"GetMessageW failed (error %lu)", ::GetLastError());
            playbackPolicy_.Shutdown();
            videoRenderer_.Stop();
            desktopHost_.Detach();
            return 2;
        }
        ::TranslateMessage(&msg);
        ::DispatchMessageW(&msg);
    }

    // Release hooks & DXGI swap chains BEFORE destroying desktop surface HWNDs.
    playbackPolicy_.Shutdown();
    videoRenderer_.Stop();
    desktopHost_.Detach();
    IPO_LOG_INFO(L"Ipotyva exiting");
    return static_cast<int>(msg.wParam);
}

bool App::CreateHostWindow(HINSTANCE instance) noexcept
{
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = &App::WndProc;
    wc.hInstance = instance;
    wc.lpszClassName = kHostWindowClass;
    if (!::RegisterClassExW(&wc))
    {
        IPO_LOG_ERROR(L"RegisterClassExW failed (error %lu)", ::GetLastError());
        return false;
    }

    // Hidden *top-level* window (not HWND_MESSAGE): message-only windows do not receive
    // broadcasts such as TaskbarCreated, WM_DISPLAYCHANGE, WM_POWERBROADCAST or SHELLHOOK.
    const HWND hwnd = ::CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kHostWindowClass, kAppName, WS_POPUP,
                                        0, 0, 0, 0, nullptr, nullptr, instance, this);
    if (!hwnd)
    {
        IPO_LOG_ERROR(L"CreateWindowExW failed (error %lu)", ::GetLastError());
        return false;
    }

    // Keep receiving TaskbarCreated even if someone launches us elevated (UIPI filter).
    (void)::ChangeWindowMessageFilterEx(hwnd, msgTaskbarCreated_, MSGFLT_ALLOW, nullptr);
    return true;
}

LRESULT CALLBACK App::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) noexcept
{
    App* self = nullptr;
    if (msg == WM_NCCREATE)
    {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        self = static_cast<App*>(cs->lpCreateParams);
        ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hostWindow_.Reset(hwnd);
    }
    else
    {
        self = reinterpret_cast<App*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self)
    {
        return self->HandleMessage(hwnd, msg, wParam, lParam);
    }
    return ::DefWindowProcW(hwnd, msg, wParam, lParam);
}

void App::OnPolicyStateChanged(void* context, policy::PauseReason reason) noexcept
{
    auto* self = static_cast<App*>(context);
    if (!self)
    {
        return;
    }
    if (self->videoRenderer_.IsRunning())
    {
        self->videoRenderer_.SetPaused(reason != policy::PauseReason::None);
    }
}

LRESULT App::HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) noexcept
{
    if (msg == msgTaskbarCreated_ && msgTaskbarCreated_ != 0)
    {
        OnExplorerRestarted();
        return 0;
    }

    if (playbackPolicy_.HandleWindowMessage(hwnd, msg, wParam, lParam))
    {
        return (msg == WM_POWERBROADCAST) ? TRUE : 0;
    }

    switch (msg)
    {
    case kMsgActivateExisting:
        OnActivateRequested();
        return 0;

    case kMsgDesktopDetached:
        OnDesktopDetached();
        return 0;

    case kMsgTogglePause:
        playbackPolicy_.ToggleUserPaused();
        return 0;

    case WM_DISPLAYCHANGE:
        IPO_LOG_INFO(L"Display configuration changed (WM_DISPLAYCHANGE)");
        ReconcileDisplays(/*forceVerify=*/false);
        playbackPolicy_.OnDisplayChanged();
        ScheduleVerify();
        return 0;

    case WM_DPICHANGED:
        IPO_LOG_INFO(L"Per-monitor DPI changed (WM_DPICHANGED: %u DPI)", HIWORD(wParam));
        ReconcileDisplays(/*forceVerify=*/false);
        playbackPolicy_.OnDisplayChanged();
        ScheduleVerify();
        return 0;

    case WM_SETTINGCHANGE:
        // Debounce bursts (theme / wallpaper slideshow / taskbar / DPI changes) into one check.
        ScheduleVerify();
        return 0;

    case WM_TIMER:
        if (wParam == kTimerReattach)
        {
            OnReattachTimer();
            return 0;
        }
        if (wParam == kTimerVerify)
        {
            OnVerifyTimer();
            return 0;
        }
        break;

    case WM_QUERYENDSESSION:
        return TRUE;

    case WM_ENDSESSION:
        if (wParam)
        {
            IPO_LOG_INFO(L"Session ending; restoring desktop");
            playbackPolicy_.Shutdown();
            videoRenderer_.Stop();
            desktopHost_.Detach();
        }
        return 0;

    case WM_CLOSE:
        ::DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        ::KillTimer(hwnd, kTimerReattach);
        ::KillTimer(hwnd, kTimerVerify);
        playbackPolicy_.Shutdown();
        videoRenderer_.Stop();
        desktopHost_.Detach();
        ::PostQuitMessage(0);
        return 0;

    case WM_NCDESTROY:
        // Window is gone: drop ownership without calling DestroyWindow again.
        (void)hostWindow_.Release();
        ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        break;

    default:
        break;
    }
    return ::DefWindowProcW(hwnd, msg, wParam, lParam);
}

void App::AttachDesktop() noexcept
{
    // If renderer is already running, release old swap chains before full Detach/Attach.
    if (videoRenderer_.IsRunning())
    {
        videoRenderer_.SyncSurfaces({}, /*waitForCompletion=*/true);
    }

    try
    {
        monitors_ = display::EnumerateMonitors();
    }
    catch (...)
    {
        monitors_.clear();
    }

    const bool attached = desktopHost_.Attach(instance_, hostWindow_.Get(), kMsgDesktopDetached, monitors_);
    if (videoRenderer_.IsRunning())
    {
        videoRenderer_.SyncSurfaces(desktopHost_.ActiveSurfaces(), /*waitForCompletion=*/false);
    }

    if (attached)
    {
        reattachAttempt_ = 0;
        if (hostWindow_)
        {
            ::KillTimer(hostWindow_.Get(), kTimerReattach);
        }
    }
    else
    {
        ScheduleReattach(/*resetBackoff=*/false);
    }
}

void App::ReconcileDisplays(bool forceVerify) noexcept
{
    std::vector<display::MonitorInfo> current;
    try
    {
        current = display::EnumerateMonitors();
    }
    catch (...)
    {
        return;
    }

    const display::MonitorDiff diff = display::DiffMonitors(monitors_, current);
    if (diff.HasChanges())
    {
        IPO_LOG_INFO(L"Monitor diff: +%zu added, ~%zu updated, -%zu removed (total=%zu)", diff.added.size(),
                     diff.updated.size(), diff.removed.size(), current.size());
    }
    else if (!forceVerify)
    {
        return;
    }

    monitors_ = std::move(current);

    std::vector<util::UniqueWindow> retired;
    const bool healthy =
        forceVerify ? desktopHost_.VerifyAndRepair(instance_, hostWindow_.Get(), kMsgDesktopDetached,
                                                   monitors_, retired)
                    : desktopHost_.ReconcileMonitors(instance_, hostWindow_.Get(), kMsgDesktopDetached,
                                                     monitors_, retired);

    // Release swap chains for any removed/replaced surfaces BEFORE destroying their HWNDs.
    if (videoRenderer_.IsRunning())
    {
        videoRenderer_.SyncSurfaces(desktopHost_.ActiveSurfaces(), /*waitForCompletion=*/!retired.empty());
    }
    desktopHost_.FinalizeRetiredSurfaces(retired);

    if (!healthy)
    {
        ScheduleReattach(/*resetBackoff=*/false);
    }
}

void App::ScheduleReattach(bool resetBackoff) noexcept
{
    if (!hostWindow_)
    {
        return;
    }
    if (resetBackoff)
    {
        reattachAttempt_ = 0;
    }
    if (reattachAttempt_ >= kReattachBackoffMs.size())
    {
        IPO_LOG_WARN(L"Re-attach backoff exhausted; waiting for TaskbarCreated or display event");
        ::KillTimer(hostWindow_.Get(), kTimerReattach);
        return;
    }

    const UINT delayMs = kReattachBackoffMs[reattachAttempt_++];
    IPO_LOG_INFO(L"Scheduling desktop re-attach #%zu in %u ms", reattachAttempt_, delayMs);
    ::SetTimer(hostWindow_.Get(), kTimerReattach, delayMs, nullptr);
}

void App::ScheduleVerify() noexcept
{
    if (hostWindow_)
    {
        ::SetTimer(hostWindow_.Get(), kTimerVerify, kVerifyDebounceMs, nullptr);
    }
}

void App::OnReattachTimer() noexcept
{
    if (hostWindow_)
    {
        ::KillTimer(hostWindow_.Get(), kTimerReattach);
    }
    AttachDesktop();
}

void App::OnVerifyTimer() noexcept
{
    if (hostWindow_)
    {
        ::KillTimer(hostWindow_.Get(), kTimerVerify);
    }
    ReconcileDisplays(/*forceVerify=*/true);
}

void App::OnExplorerRestarted() noexcept
{
    // M5 will also call TrayIcon::Recreate() here.
    IPO_LOG_INFO(L"Explorer restarted (TaskbarCreated)");
    playbackPolicy_.OnExplorerRestarted();
    ScheduleReattach(/*resetBackoff=*/true);
}

void App::OnDesktopDetached() noexcept
{
    IPO_LOG_WARN(L"Desktop surface detached unexpectedly; scheduling recovery");
    if (videoRenderer_.IsRunning())
    {
        videoRenderer_.SyncSurfaces({}, /*waitForCompletion=*/true);
    }
    ScheduleReattach(/*resetBackoff=*/true);
}

void App::OnActivateRequested() noexcept
{
    // M5: show/focus the settings window.
    IPO_LOG_INFO(L"Activation requested by a second instance");
}

} // namespace ipotyva::core
