// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#include "core/App.h"

#include "core/Identifiers.h"
#include "diag/Log.h"

namespace ipotyva::core
{

int App::Run(HINSTANCE instance) noexcept
{
    // Broadcast by Explorer every time the taskbar is (re)created, i.e. after explorer.exe restarts.
    msgTaskbarCreated_ = ::RegisterWindowMessageW(L"TaskbarCreated");

    if (!CreateHostWindow(instance))
    {
        return 1;
    }

    IPO_LOG_INFO(L"Ipotyva started");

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
            return 2;
        }
        ::TranslateMessage(&msg);
        ::DispatchMessageW(&msg);
    }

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
    // broadcasts such as TaskbarCreated, WM_DISPLAYCHANGE or WM_SETTINGCHANGE.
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

LRESULT App::HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) noexcept
{
    if (msg == msgTaskbarCreated_ && msgTaskbarCreated_ != 0)
    {
        OnExplorerRestarted();
        return 0;
    }

    switch (msg)
    {
    case kMsgActivateExisting:
        OnActivateRequested();
        return 0;

    case WM_QUERYENDSESSION:
        return TRUE;

    case WM_ENDSESSION:
        if (wParam)
        {
            // Session is ending: the process may be terminated right after we return.
            // M5: restore the user's original wallpaper here.
            IPO_LOG_INFO(L"Session ending");
        }
        return 0;

    case WM_CLOSE:
        ::DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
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

void App::OnExplorerRestarted() noexcept
{
    // M1: DesktopHost::Reattach(); M5: TrayIcon::Recreate().
    IPO_LOG_INFO(L"Explorer restarted (TaskbarCreated)");
}

void App::OnActivateRequested() noexcept
{
    // M5: show/focus the settings window.
    IPO_LOG_INFO(L"Activation requested by a second instance");
}

} // namespace ipotyva::core
