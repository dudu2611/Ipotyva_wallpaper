// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
//
// Adaptive Windows system tray icon (Dark/Light taskbar aware, DPI-scaled, 4 visual states,
// bilingual context menu, and automatic recovery after explorer.exe restarts).
#pragma once

#include "i18n/Strings.h"
#include "policy/PolicyRules.h"
#include "util/UniqueHandle.h"

#include <windows.h>

namespace ipotyva::ui
{

struct IconTraits
{
    using Type = HICON;
    static Type Invalid() noexcept { return nullptr; }
    static void Close(Type h) noexcept { (void)::DestroyIcon(h); }
};

using UniqueIcon = util::UniqueResource<IconTraits>;

enum class TrayState
{
    Idle,
    Active,
    Paused,
    Error,
};

enum class TrayCommand
{
    None,
    OpenSettings,
    ChooseVideo,
    TogglePause,
    Exit,
};

class TrayIcon
{
public:
    TrayIcon() = default;
    ~TrayIcon();

    TrayIcon(const TrayIcon&) = delete;
    TrayIcon& operator=(const TrayIcon&) = delete;

    [[nodiscard]] bool Create(HINSTANCE instance, HWND hostHwnd, UINT callbackMsg) noexcept;
    void Destroy() noexcept;
    void Recreate() noexcept;

    void Update(TrayState state, policy::PauseReason pauseReason, i18n::Language language,
                bool darkTaskbar) noexcept;
    void ShowNotification(const wchar_t* title, const wchar_t* body, bool isError) noexcept;

    // Call when callbackMsg arrives on hostHwnd. Returns a command if the user chose an action.
    [[nodiscard]] TrayCommand HandleMessage(LPARAM lParam) noexcept;

private:
    bool AddToShell() noexcept;
    void LoadStateIcon() noexcept;
    void BuildTooltip(wchar_t* out, std::size_t outCount) const noexcept;
    [[nodiscard]] TrayCommand ShowContextMenu() noexcept;

    HINSTANCE instance_ = nullptr;
    HWND hostHwnd_ = nullptr;
    UINT callbackMsg_ = 0;
    bool added_ = false;

    TrayState state_ = TrayState::Idle;
    policy::PauseReason pauseReason_ = policy::PauseReason::None;
    i18n::Language language_ = i18n::Language::Auto;
    bool darkTaskbar_ = true;
    UniqueIcon currentIcon_;
};

} // namespace ipotyva::ui
