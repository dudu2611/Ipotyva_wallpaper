// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
//
// Event-driven playback pause coordinator (zero polling).
// Subscribes to WTS session lock/unlock, kernel power notifications (display off, AC/DC,
// Energy Saver, suspend/resume), ShellHook (HSHELL_RUDEAPPACTIVATED), and low-noise WinEvent
// hooks (foreground / minimize / movesize-end) on the UI thread.
#pragma once

#include "policy/PolicyRules.h"
#include "util/UniqueHandle.h"

#include <windows.h>

namespace ipotyva::policy
{

struct PowerNotifyTraits
{
    using Type = HPOWERNOTIFY;
    static Type Invalid() noexcept { return nullptr; }
    static void Close(Type h) noexcept { (void)::UnregisterPowerSettingNotification(h); }
};

struct WinEventHookTraits
{
    using Type = HWINEVENTHOOK;
    static Type Invalid() noexcept { return nullptr; }
    static void Close(Type h) noexcept { (void)::UnhookWinEvent(h); }
};

using UniquePowerNotify = util::UniqueResource<PowerNotifyTraits>;
using UniqueWinEventHook = util::UniqueResource<WinEventHookTraits>;

class PlaybackPolicy
{
public:
    using StateChangedCallback = void (*)(void* context, PauseReason reason) noexcept;

    PlaybackPolicy() = default;
    ~PlaybackPolicy();

    PlaybackPolicy(const PlaybackPolicy&) = delete;
    PlaybackPolicy& operator=(const PlaybackPolicy&) = delete;

    // Must be called on the UI thread with the app's hidden top-level host window.
    void Initialize(HWND hostHwnd, const PolicyConfig& config, StateChangedCallback callback,
                    void* callbackContext) noexcept;
    void Shutdown() noexcept;

    // Call from App::HandleMessage. Returns true if the message was consumed by PlaybackPolicy.
    [[nodiscard]] bool HandleWindowMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) noexcept;

    // Re-registers shell hook after explorer.exe restarts.
    void OnExplorerRestarted() noexcept;

    // Re-evaluates fullscreen state after display geometry changes.
    void OnDisplayChanged() noexcept;

    void SetConfig(const PolicyConfig& config) noexcept;
    void SetUserPaused(bool paused) noexcept;
    void ToggleUserPaused() noexcept;

    [[nodiscard]] const PolicyConfig& Config() const noexcept { return config_; }
    [[nodiscard]] const SystemSignals& Signals() const noexcept { return signals_; }
    [[nodiscard]] PauseReason ActivePauseReason() const noexcept { return activeReason_; }
    [[nodiscard]] bool ShouldPause() const noexcept { return activeReason_ != PauseReason::None; }

private:
    void RefreshPowerAndRemoteState() noexcept;
    void RefreshWindowOcclusionState() noexcept;
    void ScheduleFullscreenRecheck() noexcept;
    void ScheduleOcclusionDebounce() noexcept;
    void ReevaluateAndNotify() noexcept;

    static void CALLBACK WinEventProc(HWINEVENTHOOK hook, DWORD event, HWND hwnd, LONG idObject, LONG idChild,
                                      DWORD eventThread, DWORD eventTime) noexcept;

    HWND hostHwnd_ = nullptr;
    PolicyConfig config_{};
    SystemSignals signals_{};
    PauseReason activeReason_ = PauseReason::None;
    StateChangedCallback callback_ = nullptr;
    void* callbackContext_ = nullptr;

    UINT msgShellHook_ = 0;
    bool wtsRegistered_ = false;
    bool shellHookRegistered_ = false;
    UniquePowerNotify displayStateNotify_;
    UniquePowerNotify powerSourceNotify_;
    UniquePowerNotify powerSavingNotify_;
    UniqueWinEventHook hookForeground_;
    UniqueWinEventHook hookMinimize_;
    UniqueWinEventHook hookMoveSizeEnd_;
    UniqueWinEventHook hookLocationChange_;
};

} // namespace ipotyva::policy
