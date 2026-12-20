// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#include "TestFramework.h"

#include "policy/PolicyRules.h"

namespace
{

using namespace ipotyva::policy;

WindowProbe MakeNormalFullscreenGame() noexcept
{
    WindowProbe p{};
    p.windowRect = {0, 0, 1920, 1080};
    p.monitorRect = {0, 0, 1920, 1080};
    p.workArea = {0, 0, 1920, 1032};
    p.style = WS_POPUP | WS_VISIBLE;
    p.exStyle = WS_EX_APPWINDOW;
    p.visible = true;
    p.className = L"UnrealWindow";
    return p;
}

} // namespace

IPO_TEST(PolicyRules_AllClear_Plays)
{
    const PolicyConfig cfg{};
    const SystemSignals sig{};
    IPO_CHECK(EvaluatePlaybackPolicy(cfg, sig) == PauseReason::None);
}

IPO_TEST(PolicyRules_PriorityOrder)
{
    const PolicyConfig cfg{};
    SystemSignals sig{};
    sig.maximizedApp = true;
    IPO_CHECK(EvaluatePlaybackPolicy(cfg, sig) == PauseReason::MaximizedApp);

    sig.fullscreenApp = true;
    IPO_CHECK(EvaluatePlaybackPolicy(cfg, sig) == PauseReason::FullscreenApp);

    sig.batterySaver = true;
    IPO_CHECK(EvaluatePlaybackPolicy(cfg, sig) == PauseReason::BatteryOrPowerSaver);

    sig.remoteSession = true;
    IPO_CHECK(EvaluatePlaybackPolicy(cfg, sig) == PauseReason::RemoteSession);

    sig.userPaused = true;
    IPO_CHECK(EvaluatePlaybackPolicy(cfg, sig) == PauseReason::Manual);

    sig.displayOff = true;
    IPO_CHECK(EvaluatePlaybackPolicy(cfg, sig) == PauseReason::DisplayOff);

    sig.sessionLocked = true;
    IPO_CHECK(EvaluatePlaybackPolicy(cfg, sig) == PauseReason::SessionLocked);

    sig.systemSuspended = true;
    IPO_CHECK(EvaluatePlaybackPolicy(cfg, sig) == PauseReason::SystemSuspended);
}

IPO_TEST(PolicyRules_ConfigurableFlagsRespected)
{
    PolicyConfig cfg{};
    cfg.pauseOnFullscreen = false;
    cfg.pauseOnMaximized = false;
    cfg.pauseOnBattery = false;
    cfg.pauseOnRemoteSession = false;

    SystemSignals sig{};
    sig.fullscreenApp = true;
    sig.maximizedApp = true;
    sig.onBattery = true;
    sig.batterySaver = true;
    sig.remoteSession = true;
    IPO_CHECK(EvaluatePlaybackPolicy(cfg, sig) == PauseReason::None);

    // Unconditional power/security pauses still apply even when all user toggles are off.
    sig.sessionLocked = true;
    IPO_CHECK(EvaluatePlaybackPolicy(cfg, sig) == PauseReason::SessionLocked);
}

IPO_TEST(PolicyRules_BatteryAndSaverBothTrigger)
{
    const PolicyConfig cfg{};
    SystemSignals sig{};
    sig.onBattery = true;
    IPO_CHECK(EvaluatePlaybackPolicy(cfg, sig) == PauseReason::BatteryOrPowerSaver);

    sig.onBattery = false;
    sig.batterySaver = true;
    IPO_CHECK(EvaluatePlaybackPolicy(cfg, sig) == PauseReason::BatteryOrPowerSaver);
}

IPO_TEST(FullscreenClassifier_BorderlessGameDetected)
{
    IPO_CHECK(IsFullscreenWindow(MakeNormalFullscreenGame()));

    // Negative multi-monitor coordinates (left monitor).
    WindowProbe leftGame = MakeNormalFullscreenGame();
    leftGame.monitorRect = {-1920, 0, 0, 1080};
    leftGame.windowRect = {-1920, 0, 0, 1080};
    IPO_CHECK(IsFullscreenWindow(leftGame));
}

IPO_TEST(FullscreenClassifier_MaximizedAppAboveTaskbarNotFullscreen)
{
    WindowProbe browser = MakeNormalFullscreenGame();
    browser.className = L"Chrome_WidgetWin_1";
    browser.windowRect = {0, 0, 1920, 1032}; // 48 px taskbar visible at bottom
    IPO_CHECK(!IsFullscreenWindow(browser));
}

IPO_TEST(FullscreenClassifier_IgnoresDesktopAndTaskbar)
{
    for (const wchar_t* cls : {L"Progman", L"WorkerW", L"SHELLDLL_DefView", L"Shell_TrayWnd",
                               L"Shell_SecondaryTrayWnd", L"Windows.UI.Core.CoreWindow"})
    {
        WindowProbe p = MakeNormalFullscreenGame();
        p.className = cls;
        IPO_CHECK(!IsFullscreenWindow(p));
    }
}

IPO_TEST(FullscreenClassifier_IgnoresOverlaysCloakedMinimizedAndOwnProcess)
{
    WindowProbe overlay = MakeNormalFullscreenGame();
    overlay.exStyle = WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST;
    IPO_CHECK(!IsFullscreenWindow(overlay));

    WindowProbe cloaked = MakeNormalFullscreenGame();
    cloaked.cloaked = true;
    IPO_CHECK(!IsFullscreenWindow(cloaked));

    WindowProbe minimized = MakeNormalFullscreenGame();
    minimized.minimized = true;
    IPO_CHECK(!IsFullscreenWindow(minimized));

    WindowProbe own = MakeNormalFullscreenGame();
    own.isOwnProcess = true;
    IPO_CHECK(!IsFullscreenWindow(own));
}

IPO_TEST(MaximizedClassifier_DetectsMaximizedAndFiltersNonOccludingWindows)
{
    WindowProbe chrome{};
    chrome.monitorRect = {0, 0, 1920, 1080};
    chrome.workArea = {0, 0, 1920, 1032};
    chrome.windowRect = {0, 0, 1920, 1032};
    chrome.style = WS_OVERLAPPEDWINDOW | WS_VISIBLE | WS_MAXIMIZE;
    chrome.exStyle = WS_EX_APPWINDOW;
    chrome.visible = true;
    chrome.zoomed = true;
    chrome.className = L"Chrome_WidgetWin_1";
    IPO_CHECK(IsMaximizedWindow(chrome));
    IPO_CHECK(!IsFullscreenWindow(chrome));

    // Borderless app filling work area even without WS_MAXIMIZE flag.
    WindowProbe borderlessMax = chrome;
    borderlessMax.zoomed = false;
    IPO_CHECK(IsMaximizedWindow(borderlessMax));

    // Half-screen snapped window does not occlude the desktop.
    WindowProbe halfScreen = borderlessMax;
    halfScreen.windowRect = {0, 0, 960, 1032};
    IPO_CHECK(!IsMaximizedWindow(halfScreen));

    // Translucent terminal should not count as opaque occlusion.
    WindowProbe translucent = chrome;
    translucent.translucent = true;
    IPO_CHECK(!IsMaximizedWindow(translucent));

    // Shell desktop/taskbar, minimized, cloaked, overlays, and own process are excluded.
    WindowProbe shell = chrome;
    shell.className = L"Progman";
    IPO_CHECK(!IsMaximizedWindow(shell));

    WindowProbe minWin = chrome;
    minWin.minimized = true;
    IPO_CHECK(!IsMaximizedWindow(minWin));

    WindowProbe ownWin = chrome;
    ownWin.isOwnProcess = true;
    IPO_CHECK(!IsMaximizedWindow(ownWin));
}
