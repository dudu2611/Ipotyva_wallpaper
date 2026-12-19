// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#include "ui/TrayIcon.h"

#include "diag/Log.h"
#include "resource.h"

#include <shellapi.h>
#include <strsafe.h>

namespace ipotyva::ui
{
namespace
{

constexpr UINT kTrayIconId = 1;
constexpr UINT kCmdOpenSettings = 1001;
constexpr UINT kCmdChooseVideo = 1002;
constexpr UINT kCmdTogglePause = 1003;
constexpr UINT kCmdExit = 1004;

UINT SelectIconResourceId(TrayState state, bool darkTaskbar) noexcept
{
    if (darkTaskbar)
    {
        switch (state)
        {
        case TrayState::Active:
            return IDI_TRAY_DARK_ACTIVE;
        case TrayState::Paused:
            return IDI_TRAY_DARK_PAUSED;
        case TrayState::Error:
            return IDI_TRAY_DARK_ERROR;
        case TrayState::Idle:
        default:
            return IDI_TRAY_DARK_IDLE;
        }
    }
    switch (state)
    {
    case TrayState::Active:
        return IDI_TRAY_LIGHT_ACTIVE;
    case TrayState::Paused:
        return IDI_TRAY_LIGHT_PAUSED;
    case TrayState::Error:
        return IDI_TRAY_LIGHT_ERROR;
    case TrayState::Idle:
    default:
        return IDI_TRAY_LIGHT_IDLE;
    }
}

struct MenuTraits
{
    using Type = HMENU;
    static Type Invalid() noexcept { return nullptr; }
    static void Close(Type h) noexcept { (void)::DestroyMenu(h); }
};

using UniqueMenu = util::UniqueResource<MenuTraits>;

} // namespace

TrayIcon::~TrayIcon()
{
    Destroy();
}

bool TrayIcon::Create(HINSTANCE instance, HWND hostHwnd, UINT callbackMsg) noexcept
{
    Destroy();
    instance_ = instance;
    hostHwnd_ = hostHwnd;
    callbackMsg_ = callbackMsg;
    LoadStateIcon();
    return AddToShell();
}

void TrayIcon::Destroy() noexcept
{
    if (added_ && hostHwnd_)
    {
        NOTIFYICONDATAW nid{};
        nid.cbSize = sizeof(nid);
        nid.hWnd = hostHwnd_;
        nid.uID = kTrayIconId;
        (void)::Shell_NotifyIconW(NIM_DELETE, &nid);
    }
    added_ = false;
    currentIcon_.Reset();
}

void TrayIcon::Recreate() noexcept
{
    if (!hostHwnd_ || !instance_)
    {
        return;
    }
    added_ = false;
    LoadStateIcon();
    (void)AddToShell();
}

void TrayIcon::Update(TrayState state, policy::PauseReason pauseReason, i18n::Language language,
                      bool darkTaskbar) noexcept
{
    const bool iconChanged = (state != state_) || (darkTaskbar != darkTaskbar_) || !currentIcon_;
    state_ = state;
    pauseReason_ = pauseReason;
    language_ = language;
    darkTaskbar_ = darkTaskbar;

    if (iconChanged)
    {
        LoadStateIcon();
    }

    if (!added_)
    {
        (void)AddToShell();
        return;
    }

    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hostHwnd_;
    nid.uID = kTrayIconId;
    nid.uFlags = NIF_ICON | NIF_TIP;
    nid.hIcon = currentIcon_.Get();
    BuildTooltip(nid.szTip, ARRAYSIZE(nid.szTip));
    if (!::Shell_NotifyIconW(NIM_MODIFY, &nid))
    {
        IPO_LOG_WARN(L"Shell_NotifyIconW(NIM_MODIFY) failed; attempting recreate");
        Recreate();
    }
}

void TrayIcon::ShowNotification(const wchar_t* title, const wchar_t* body, bool isError) noexcept
{
    if (!added_ || !hostHwnd_ || !title || !body)
    {
        return;
    }
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hostHwnd_;
    nid.uID = kTrayIconId;
    nid.uFlags = NIF_INFO;
    nid.dwInfoFlags = (isError ? NIIF_WARNING : NIIF_INFO) | NIIF_NOSOUND;
    (void)::StringCchCopyW(nid.szInfoTitle, ARRAYSIZE(nid.szInfoTitle), title);
    (void)::StringCchCopyW(nid.szInfo, ARRAYSIZE(nid.szInfo), body);
    (void)::Shell_NotifyIconW(NIM_MODIFY, &nid);
}

TrayCommand TrayIcon::HandleMessage(LPARAM lParam) noexcept
{
    const UINT evt = static_cast<UINT>(LOWORD(lParam));
    switch (evt)
    {
    case WM_LBUTTONUP:
    case WM_LBUTTONDBLCLK:
    case NIN_SELECT:
    case NIN_KEYSELECT:
        return TrayCommand::OpenSettings;

    case WM_RBUTTONUP:
    case WM_CONTEXTMENU:
        return ShowContextMenu();

    default:
        return TrayCommand::None;
    }
}

bool TrayIcon::AddToShell() noexcept
{
    if (!hostHwnd_ || !::IsWindow(hostHwnd_))
    {
        return false;
    }

    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hostHwnd_;
    nid.uID = kTrayIconId;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nid.uCallbackMessage = callbackMsg_;
    nid.hIcon = currentIcon_.Get();
    BuildTooltip(nid.szTip, ARRAYSIZE(nid.szTip));

    if (!::Shell_NotifyIconW(NIM_ADD, &nid))
    {
        IPO_LOG_WARN(L"Shell_NotifyIconW(NIM_ADD) failed (error %lu)", ::GetLastError());
        return false;
    }

    nid.uVersion = NOTIFYICON_VERSION_4;
    (void)::Shell_NotifyIconW(NIM_SETVERSION, &nid);
    added_ = true;
    return true;
}

void TrayIcon::LoadStateIcon() noexcept
{
    if (!instance_)
    {
        return;
    }
    const UINT dpi = hostHwnd_ ? ::GetDpiForWindow(hostHwnd_) : 96;
    const int cx = ::GetSystemMetricsForDpi(SM_CXSMICON, dpi);
    const int cy = ::GetSystemMetricsForDpi(SM_CYSMICON, dpi);
    const UINT resId = SelectIconResourceId(state_, darkTaskbar_);
    currentIcon_.Reset(static_cast<HICON>(
        ::LoadImageW(instance_, MAKEINTRESOURCEW(resId), IMAGE_ICON, cx, cy, LR_DEFAULTCOLOR)));
}

void TrayIcon::BuildTooltip(wchar_t* out, std::size_t outCount) const noexcept
{
    using i18n::StringId;
    switch (state_)
    {
    case TrayState::Active:
        (void)::StringCchCopyW(out, outCount, i18n::Tr(language_, StringId::TrayTipPlaying));
        break;
    case TrayState::Paused:
        if (pauseReason_ != policy::PauseReason::None)
        {
            (void)::StringCchPrintfW(out, outCount, L"%s (%s)", i18n::Tr(language_, StringId::TrayTipPaused),
                                     i18n::PauseReasonLabel(language_, pauseReason_));
        }
        else
        {
            (void)::StringCchCopyW(out, outCount, i18n::Tr(language_, StringId::TrayTipPaused));
        }
        break;
    case TrayState::Error:
        (void)::StringCchCopyW(out, outCount, i18n::Tr(language_, StringId::TrayTipError));
        break;
    case TrayState::Idle:
    default:
        (void)::StringCchCopyW(out, outCount, i18n::Tr(language_, StringId::TrayTipIdle));
        break;
    }
}

TrayCommand TrayIcon::ShowContextMenu() noexcept
{
    using i18n::StringId;
    UniqueMenu menu{::CreatePopupMenu()};
    if (!menu)
    {
        return TrayCommand::None;
    }

    (void)::AppendMenuW(menu.Get(), MF_STRING, kCmdOpenSettings, i18n::Tr(language_, StringId::TrayOpenSettings));
    (void)::SetMenuDefaultItem(menu.Get(), kCmdOpenSettings, FALSE);
    (void)::AppendMenuW(menu.Get(), MF_STRING, kCmdChooseVideo, i18n::Tr(language_, StringId::TrayChooseVideo));
    (void)::AppendMenuW(menu.Get(), MF_SEPARATOR, 0, nullptr);

    const bool hasVideo = (state_ == TrayState::Active || state_ == TrayState::Paused);
    wchar_t pauseItem[128]{};
    if (state_ == TrayState::Paused)
    {
        if (pauseReason_ != policy::PauseReason::None && pauseReason_ != policy::PauseReason::Manual)
        {
            (void)::StringCchPrintfW(pauseItem, ARRAYSIZE(pauseItem), L"%s (%s)",
                                     i18n::Tr(language_, StringId::TrayResume),
                                     i18n::PauseReasonLabel(language_, pauseReason_));
        }
        else
        {
            (void)::StringCchCopyW(pauseItem, ARRAYSIZE(pauseItem), i18n::Tr(language_, StringId::TrayResume));
        }
    }
    else
    {
        (void)::StringCchCopyW(pauseItem, ARRAYSIZE(pauseItem), i18n::Tr(language_, StringId::TrayPause));
    }

    const UINT pauseFlags = MF_STRING | (hasVideo ? 0u : MF_GRAYED);
    (void)::AppendMenuW(menu.Get(), pauseFlags, kCmdTogglePause, pauseItem);
    (void)::AppendMenuW(menu.Get(), MF_SEPARATOR, 0, nullptr);
    (void)::AppendMenuW(menu.Get(), MF_STRING, kCmdExit, i18n::Tr(language_, StringId::TrayExitRestore));

    POINT cursor{};
    ::GetCursorPos(&cursor);
    // Required by Win32 shell guidelines so clicking outside dismisses the tray menu cleanly.
    (void)::SetForegroundWindow(hostHwnd_);
    const UINT chosen = static_cast<UINT>(::TrackPopupMenuEx(
        menu.Get(), TPM_RIGHTBUTTON | TPM_NONOTIFY | TPM_RETURNCMD | TPM_BOTTOMALIGN, cursor.x, cursor.y,
        hostHwnd_, nullptr));
    ::PostMessageW(hostHwnd_, WM_NULL, 0, 0);

    switch (chosen)
    {
    case kCmdOpenSettings:
        return TrayCommand::OpenSettings;
    case kCmdChooseVideo:
        return TrayCommand::ChooseVideo;
    case kCmdTogglePause:
        return TrayCommand::TogglePause;
    case kCmdExit:
        return TrayCommand::Exit;
    default:
        return TrayCommand::None;
    }
}

} // namespace ipotyva::ui
