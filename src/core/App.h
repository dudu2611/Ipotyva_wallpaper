// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
//
// Application lifecycle: owns the hidden host window and the UI-thread message loop.
// Later milestones plug DesktopHost, Renderer, PlaybackPolicy and the tray into this class.
#pragma once

#include "util/UniqueHandle.h"

#include <windows.h>

namespace ipotyva::core
{

class App
{
public:
    App() = default;
    App(const App&) = delete;
    App& operator=(const App&) = delete;

    // Returns the process exit code.
    [[nodiscard]] int Run(HINSTANCE instance) noexcept;

private:
    bool CreateHostWindow(HINSTANCE instance) noexcept;
    LRESULT HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) noexcept;
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) noexcept;

    void OnExplorerRestarted() noexcept;
    void OnActivateRequested() noexcept;

    util::UniqueWindow hostWindow_;
    UINT msgTaskbarCreated_ = 0;
};

} // namespace ipotyva::core
