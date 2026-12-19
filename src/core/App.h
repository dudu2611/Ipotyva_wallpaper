// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
//
// Application lifecycle: owns the hidden host window, DesktopHost, VideoRenderer, and UI message loop.
// Later milestones plug MonitorManager, PlaybackPolicy, Config, SettingsWindow and TrayIcon here.
#pragma once

#include "desktop/DesktopHost.h"
#include "render/ScaleLayout.h"
#include "render/VideoRenderer.h"
#include "util/UniqueHandle.h"

#include <windows.h>

#include <cstddef>
#include <string>

namespace ipotyva::core
{

struct AppOptions
{
    std::wstring videoPath;
    render::ScaleMode scaleMode = render::ScaleMode::Fill;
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

    void AttachDesktop() noexcept;
    void SyncRendererSurface() noexcept;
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
    desktop::DesktopHost desktopHost_;
    render::VideoRenderer videoRenderer_;
    UINT msgTaskbarCreated_ = 0;
    std::size_t reattachAttempt_ = 0;
};

} // namespace ipotyva::core
