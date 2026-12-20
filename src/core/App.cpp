// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#include "core/App.h"

#include "core/Identifiers.h"
#include "diag/CrashHandler.h"
#include "diag/Log.h"
#include "sys/Autostart.h"
#include "sys/Hardening.h"
#include "ui/Theme.h"

#include <shellapi.h>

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

    ui::RefreshAppDarkModeSupport();

    appDataDir_ = config::GetAppDataDir();
    if (!appDataDir_.empty())
    {
        (void)diag::CheckAndRecoverDirtyShutdown(appDataDir_);
    }

    // Load persisted configuration and apply any CLI overrides (session-only unless changed in UI).
    config_ = config::LoadConfig();
    if (options_.videoOverride.has_value())
    {
        config_.videoPath = *options_.videoOverride;
    }
    if (options_.scaleOverride.has_value())
    {
        config_.scaleMode = *options_.scaleOverride;
    }
    autostartEnabled_ = sys::IsAutostartEnabled();

    msgTaskbarCreated_ = ::RegisterWindowMessageW(L"TaskbarCreated");

    if (!CreateHostWindow(instance))
    {
        return 1;
    }

    IPO_LOG_INFO(L"Ipotyva started (hasVideo=%d, minimized=%d)", config_.videoPath.empty() ? 0 : 1,
                 options_.startMinimized ? 1 : 0);

    try
    {
        monitors_ = display::EnumerateMonitors();
    }
    catch (...)
    {
        monitors_.clear();
    }

    playbackPolicy_.Initialize(hostWindow_.Get(), config_.policy, &App::OnPolicyStateChanged, this);
    (void)trayIcon_.Create(instance_, hostWindow_.Get(), kMsgTrayIcon);

    if (!config_.videoPath.empty())
    {
        ApplyVideoSelection(config_.videoPath, /*persistConfig=*/false);
    }
    else
    {
        RefreshTrayAndSettings(/*thumbnailChanged=*/true);
    }

    // Show Settings automatically on first launch (no video configured) or when explicitly requested.
    if (options_.openSettingsOnStart || (config_.videoPath.empty() && !options_.startMinimized))
    {
        OpenSettingsWindow();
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
            break;
        }
        ::TranslateMessage(&msg);
        ::DispatchMessageW(&msg);
    }

    settingsWindow_.Destroy();
    trayIcon_.Destroy();
    playbackPolicy_.Shutdown();
    videoRenderer_.Stop();
    desktopHost_.Detach();
    diag::ClearDesktopSessionActive(appDataDir_);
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
    self->RefreshTrayAndSettings(/*thumbnailChanged=*/false);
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

    case kMsgTrayIcon:
        switch (trayIcon_.HandleMessage(lParam))
        {
        case ui::TrayCommand::OpenSettings:
            OpenSettingsWindow();
            break;
        case ui::TrayCommand::ChooseVideo:
            PromptChooseVideo();
            break;
        case ui::TrayCommand::TogglePause:
            playbackPolicy_.ToggleUserPaused();
            break;
        case ui::TrayCommand::Exit:
            ::DestroyWindow(hwnd);
            break;
        case ui::TrayCommand::None:
        default:
            break;
        }
        return 0;

    case kMsgMediaState:
        OnMediaStateChanged(static_cast<media::VideoState>(wParam),
                            static_cast<media::MfInitResult>(lParam));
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

    case WM_DWMCOLORIZATIONCOLORCHANGED:
        settingsWindow_.RefreshTheme();
        RefreshTrayAndSettings(/*thumbnailChanged=*/false);
        return 0;

    case WM_SETTINGCHANGE:
        ui::RefreshAppDarkModeSupport();
        settingsWindow_.RefreshTheme();
        RefreshTrayAndSettings(/*thumbnailChanged=*/false);
        if (!config_.videoPath.empty())
        {
            ScheduleVerify();
        }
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
            settingsWindow_.Destroy();
            trayIcon_.Destroy();
            playbackPolicy_.Shutdown();
            videoRenderer_.Stop();
            desktopHost_.Detach();
            diag::ClearDesktopSessionActive(appDataDir_);
        }
        return 0;

    case WM_CLOSE:
        ::DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        ::KillTimer(hwnd, kTimerReattach);
        ::KillTimer(hwnd, kTimerVerify);
        settingsWindow_.Destroy();
        trayIcon_.Destroy();
        playbackPolicy_.Shutdown();
        videoRenderer_.Stop();
        desktopHost_.Detach();
        diag::ClearDesktopSessionActive(appDataDir_);
        ::PostQuitMessage(0);
        return 0;

    case WM_NCDESTROY:
        (void)hostWindow_.Release();
        ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        break;

    default:
        break;
    }
    return ::DefWindowProcW(hwnd, msg, wParam, lParam);
}

void App::ApplyVideoSelection(const std::wstring& path, bool persistConfig) noexcept
{
    if (path.empty())
    {
        ClearVideo(persistConfig);
        return;
    }

    config_.videoPath = path;
    mediaError_ = false;
    if (persistConfig)
    {
        (void)config::SaveConfig(config_);
    }

    try
    {
        videoMeta_ = ui::ExtractVideoMetadataAndThumbnail(config_.videoPath);
    }
    catch (...)
    {
        videoMeta_ = {};
    }

    desktopHost_.SetExternalRenderer(true);
    if (!desktopHost_.IsAttached())
    {
        AttachDesktop();
    }

    if (!videoRenderer_.IsRunning())
    {
        if (!videoRenderer_.Start(desktopHost_.ActiveSurfaces(), hostWindow_.Get(), kMsgMediaState))
        {
            IPO_LOG_ERROR(L"Failed to start VideoRenderer");
            mediaError_ = true;
            RefreshTrayAndSettings(/*thumbnailChanged=*/true);
            return;
        }
    }

    playbackPolicy_.SetUserPaused(false);
    videoRenderer_.SetScaleMode(config_.scaleMode);
    videoRenderer_.SetPaused(playbackPolicy_.ShouldPause());
    videoRenderer_.LoadVideo(config_.videoPath);

    RefreshTrayAndSettings(/*thumbnailChanged=*/true);
}

void App::ClearVideo(bool persistConfig) noexcept
{
    config_.videoPath.clear();
    mediaError_ = false;
    videoMeta_ = {};
    playbackPolicy_.SetUserPaused(false);

    if (persistConfig)
    {
        (void)config::SaveConfig(config_);
    }

    DetachDesktopSafely();
    RefreshTrayAndSettings(/*thumbnailChanged=*/true);
}

void App::SetScaleMode(render::ScaleMode mode, bool persistConfig) noexcept
{
    if (config_.scaleMode == mode)
    {
        return;
    }
    config_.scaleMode = mode;
    if (persistConfig)
    {
        (void)config::SaveConfig(config_);
    }
    if (videoRenderer_.IsRunning())
    {
        videoRenderer_.SetScaleMode(mode);
    }
    RefreshTrayAndSettings(/*thumbnailChanged=*/false);
}

void App::SetPolicyConfig(const policy::PolicyConfig& policyCfg) noexcept
{
    config_.policy = policyCfg;
    (void)config::SaveConfig(config_);
    playbackPolicy_.SetConfig(policyCfg);
    RefreshTrayAndSettings(/*thumbnailChanged=*/false);
}

void App::SetAutostart(bool enabled) noexcept
{
    if (sys::SetAutostartEnabled(enabled))
    {
        autostartEnabled_ = enabled;
    }
    else
    {
        autostartEnabled_ = sys::IsAutostartEnabled();
    }
    RefreshTrayAndSettings(/*thumbnailChanged=*/false);
}

void App::SetLanguage(i18n::Language lang) noexcept
{
    if (config_.language == lang)
    {
        return;
    }
    config_.language = lang;
    (void)config::SaveConfig(config_);
    RefreshTrayAndSettings(/*thumbnailChanged=*/false);
}

void App::OpenSettingsWindow() noexcept
{
    try
    {
        settingsWindow_.Show(instance_, BuildSettingsState(), BuildSettingsCallbacks());
    }
    catch (...)
    {
        IPO_LOG_ERROR(L"Failed to open SettingsWindow");
    }
}

void App::PromptChooseVideo() noexcept
{
    const HWND owner = settingsWindow_.IsVisible() ? settingsWindow_.Hwnd() : hostWindow_.Get();
    const std::wstring chosen = ui::SettingsWindow::PickVideoFile(owner, config_.language);
    if (!chosen.empty())
    {
        ApplyVideoSelection(chosen, /*persistConfig=*/true);
    }
}

void App::OpenDataFolder() noexcept
{
    try
    {
        const std::wstring dir = config::GetAppDataDir();
        if (!dir.empty())
        {
            (void)::ShellExecuteW(nullptr, L"open", dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
    }
    catch (...)
    {
    }
}

void App::OnMediaStateChanged(media::VideoState state, media::MfInitResult mfStatus) noexcept
{
    using i18n::StringId;
    if (state == media::VideoState::Ready)
    {
        mediaError_ = false;
        RefreshTrayAndSettings(/*thumbnailChanged=*/false);
        return;
    }

    if (state == media::VideoState::Error && !config_.videoPath.empty())
    {
        mediaError_ = true;
        // Restore original desktop cleanly instead of leaving an empty wallpaper host attached.
        DetachDesktopSafely();
        RefreshTrayAndSettings(/*thumbnailChanged=*/false);

        if (mfStatus == media::MfInitResult::MissingMediaFeaturePack)
        {
            trayIcon_.ShowNotification(i18n::Tr(config_.language, StringId::ErrMissingMediaPackTitle),
                                       i18n::Tr(config_.language, StringId::ErrMissingMediaPackBody),
                                       /*isError=*/true);
        }
        else
        {
            trayIcon_.ShowNotification(i18n::Tr(config_.language, StringId::ErrVideoOpenTitle),
                                       i18n::Tr(config_.language, StringId::ErrVideoOpenBody),
                                       /*isError=*/true);
        }
    }
}

ui::TrayState App::ComputeTrayState() const noexcept
{
    if (mediaError_)
    {
        return ui::TrayState::Error;
    }
    if (config_.videoPath.empty())
    {
        return ui::TrayState::Idle;
    }
    if (playbackPolicy_.ShouldPause())
    {
        return ui::TrayState::Paused;
    }
    return ui::TrayState::Active;
}

ui::SettingsViewState App::BuildSettingsState() const
{
    ui::SettingsViewState s{};
    s.config = config_;
    s.autostartEnabled = autostartEnabled_;
    s.playbackState = ComputeTrayState();
    s.pauseReason = playbackPolicy_.ActivePauseReason();
    s.monitorCount = monitors_.empty() ? 1 : monitors_.size();
    if (!monitors_.empty())
    {
        s.primaryMonitorWidth = monitors_[0].Width();
        s.primaryMonitorHeight = monitors_[0].Height();
    }
    s.videoMeta = videoMeta_;
    return s;
}

ui::SettingsCallbacks App::BuildSettingsCallbacks() noexcept
{
    ui::SettingsCallbacks cb{};
    cb.context = this;
    cb.onChooseVideo = [](void* ctx) noexcept { static_cast<App*>(ctx)->PromptChooseVideo(); };
    cb.onTogglePause = [](void* ctx) noexcept { static_cast<App*>(ctx)->playbackPolicy_.ToggleUserPaused(); };
    cb.onRemoveVideo = [](void* ctx) noexcept { static_cast<App*>(ctx)->ClearVideo(/*persistConfig=*/true); };
    cb.onScaleModeChanged = [](void* ctx, render::ScaleMode m) noexcept {
        static_cast<App*>(ctx)->SetScaleMode(m, /*persistConfig=*/true);
    };
    cb.onPolicyChanged = [](void* ctx, const policy::PolicyConfig& p) noexcept {
        static_cast<App*>(ctx)->SetPolicyConfig(p);
    };
    cb.onAutostartChanged = [](void* ctx, bool enabled) noexcept {
        static_cast<App*>(ctx)->SetAutostart(enabled);
    };
    cb.onLanguageChanged = [](void* ctx, i18n::Language lang) noexcept {
        static_cast<App*>(ctx)->SetLanguage(lang);
    };
    cb.onOpenDataFolder = [](void* ctx) noexcept { static_cast<App*>(ctx)->OpenDataFolder(); };
    cb.onRestoreWallpaper = [](void* ctx) noexcept {
        static_cast<App*>(ctx)->ClearVideo(/*persistConfig=*/true);
    };
    return cb;
}

void App::RefreshTrayAndSettings(bool thumbnailChanged) noexcept
{
    const ui::TrayState trayState = ComputeTrayState();
    const bool wantEcoQos = (trayState != ui::TrayState::Active);
    if (wantEcoQos != ecoQosActive_)
    {
        ecoQosActive_ = wantEcoQos;
        sys::SetIdleEcoQos(ecoQosActive_);
    }

    const ui::ThemePalette palette = ui::QueryThemePalette();
    trayIcon_.Update(trayState, playbackPolicy_.ActivePauseReason(), config_.language, palette.darkTaskbar);
    try
    {
        settingsWindow_.UpdateState(BuildSettingsState(), thumbnailChanged);
    }
    catch (...)
    {
    }
}

void App::AttachDesktop() noexcept
{
    if (config_.videoPath.empty())
    {
        return;
    }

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
        diag::MarkDesktopSessionActive(appDataDir_);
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

void App::DetachDesktopSafely() noexcept
{
    if (hostWindow_)
    {
        ::KillTimer(hostWindow_.Get(), kTimerReattach);
        ::KillTimer(hostWindow_.Get(), kTimerVerify);
    }
    if (videoRenderer_.IsRunning())
    {
        videoRenderer_.LoadVideo(L"");
        videoRenderer_.SyncSurfaces({}, /*waitForCompletion=*/true);
    }
    desktopHost_.Detach();
    diag::ClearDesktopSessionActive(appDataDir_);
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
    RefreshTrayAndSettings(/*thumbnailChanged=*/false);

    if (config_.videoPath.empty() || mediaError_)
    {
        return;
    }

    std::vector<util::UniqueWindow> retired;
    const bool healthy =
        forceVerify ? desktopHost_.VerifyAndRepair(instance_, hostWindow_.Get(), kMsgDesktopDetached,
                                                   monitors_, retired)
                    : desktopHost_.ReconcileMonitors(instance_, hostWindow_.Get(), kMsgDesktopDetached,
                                                     monitors_, retired);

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
    if (!hostWindow_ || config_.videoPath.empty() || mediaError_)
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
    IPO_LOG_INFO(L"Explorer restarted (TaskbarCreated)");
    trayIcon_.Recreate();
    RefreshTrayAndSettings(/*thumbnailChanged=*/false);
    playbackPolicy_.OnExplorerRestarted();
    if (!config_.videoPath.empty() && !mediaError_)
    {
        ScheduleReattach(/*resetBackoff=*/true);
    }
}

void App::OnDesktopDetached() noexcept
{
    IPO_LOG_WARN(L"Desktop surface detached unexpectedly; scheduling recovery");
    if (videoRenderer_.IsRunning())
    {
        videoRenderer_.SyncSurfaces({}, /*waitForCompletion=*/true);
    }
    if (!config_.videoPath.empty() && !mediaError_)
    {
        ScheduleReattach(/*resetBackoff=*/true);
    }
}

void App::OnActivateRequested() noexcept
{
    IPO_LOG_INFO(L"Activation requested by a second instance; showing settings");
    OpenSettingsWindow();
}

} // namespace ipotyva::core
