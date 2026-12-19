// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
//
// Application lifecycle: owns the hidden host window, MonitorManager state, DesktopHost,
// VideoRenderer, PlaybackPolicy, and UI message loop.
// Later milestones plug Config, SettingsWindow, i18n and TrayIcon here.
#pragma once

#include "desktop/DesktopHost.h"
#include "display/MonitorManager.h"
#include "policy/PlaybackPolicy.h"
#include "render/ScaleLayout.h"
#include "render/VideoRenderer.h"
#include "util/UniqueHandle.h"

#include <windows.h>

#include <cstddef>
#include <string>
#include <vector>

namespace ipotyva::core
{

struct AppOptions
{
    std::wstring videoPath;
    render::ScaleMode scaleMode = render::ScaleMode::Fill;
    policy::PolicyConfig policyConfig{};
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

    void AttachDesktop() noexcept;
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
    util::UniqueWindow hostWindow_;
    std::vector<display::MonitorInfo> monitors_;
    desktop::DesktopHost desktopHost_;
    render::VideoRenderer videoRenderer_;
    policy::PlaybackPolicy playbackPolicy_;
    UINT msgTaskbarCreated_ = 0;
    std::size_t reattachAttempt_ = 0;
};

} // namespace ipotyva::core
