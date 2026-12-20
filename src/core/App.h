// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
//
// Application lifecycle coordinator: owns the hidden host window, Config, Autostart,
// MonitorManager, DesktopHost, VideoRenderer, PlaybackPolicy, TrayIcon, and SettingsWindow.
#pragma once

#include "config/Config.h"
#include "desktop/DesktopHost.h"
#include "display/MonitorManager.h"
#include "policy/PlaybackPolicy.h"
#include "render/ScaleLayout.h"
#include "render/VideoRenderer.h"
#include "ui/SettingsWindow.h"
#include "ui/TrayIcon.h"
#include "ui/VideoThumbnail.h"
#include "util/UniqueHandle.h"

#include <windows.h>

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace ipotyva::core
{

struct AppOptions
{
    std::optional<std::wstring> videoOverride;
    std::optional<render::ScaleMode> scaleOverride;
    bool startMinimized = false;
    bool openSettingsOnStart = false;
};

class App
{
public:
    App() = default;
    App(const App&) = delete;
    App& operator=(const App&) = delete;

    // Returns the process exit code.
    [[nodiscard]] int Run(HINSTANCE instance, const AppOptions& options = {}) noexcept;

private:
    bool CreateHostWindow(HINSTANCE instance) noexcept;
    LRESULT HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) noexcept;
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) noexcept;
    static void OnPolicyStateChanged(void* context, policy::PauseReason reason) noexcept;

    void ApplyVideoSelection(const std::wstring& path, bool persistConfig) noexcept;
    void ClearVideo(bool persistConfig) noexcept;
    void SetScaleMode(render::ScaleMode mode, bool persistConfig) noexcept;
    void SetPolicyConfig(const policy::PolicyConfig& policyCfg) noexcept;
    void SetAutostart(bool enabled) noexcept;
    void SetLanguage(i18n::Language lang) noexcept;
    void OpenSettingsWindow() noexcept;
    void PromptChooseVideo() noexcept;
    void OpenDataFolder() noexcept;
    void OnMediaStateChanged(media::VideoState state, media::MfInitResult mfStatus) noexcept;

    void RefreshTrayAndSettings(bool thumbnailChanged) noexcept;
    [[nodiscard]] ui::TrayState ComputeTrayState() const noexcept;
    [[nodiscard]] ui::SettingsViewState BuildSettingsState() const;
    [[nodiscard]] ui::SettingsCallbacks BuildSettingsCallbacks() noexcept;

    void AttachDesktop() noexcept;
    void DetachDesktopSafely() noexcept;
    void ReconcileDisplays(bool forceVerify) noexcept;
    void ScheduleReattach(bool resetBackoff) noexcept;
    void ScheduleVerify() noexcept;
    void OnReattachTimer() noexcept;
    void OnVerifyTimer() noexcept;
    void OnExplorerRestarted() noexcept;
    void OnDesktopDetached() noexcept;
    void OnActivateRequested() noexcept;

    HINSTANCE instance_ = nullptr;
    AppOptions options_{};
    std::wstring appDataDir_;
    config::AppConfig config_{};
    bool autostartEnabled_ = false;
    bool mediaError_ = false;
    bool ecoQosActive_ = false;
    ui::VideoMetadata videoMeta_{};

    util::UniqueWindow hostWindow_;
    std::vector<display::MonitorInfo> monitors_;
    desktop::DesktopHost desktopHost_;
    render::VideoRenderer videoRenderer_;
    policy::PlaybackPolicy playbackPolicy_;
    ui::TrayIcon trayIcon_;
    ui::SettingsWindow settingsWindow_;
    UINT msgTaskbarCreated_ = 0;
    std::size_t reattachAttempt_ = 0;
};

} // namespace ipotyva::core
