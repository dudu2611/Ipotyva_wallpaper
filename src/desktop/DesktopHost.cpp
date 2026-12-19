// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#include "desktop/DesktopHost.h"

#include "core/Identifiers.h"
#include "diag/Log.h"

namespace ipotyva::desktop
{
namespace
{

// M1 visual verification color: Ipotyva Verde-Mata escuro (#1D755C).
// Replaced by Direct3D 11 swap chain rendering in M2.
constexpr COLORREF kM1SolidColor = RGB(29, 117, 92);

RECT GetVirtualScreenRect() noexcept
{
    RECT r{};
    r.left = ::GetSystemMetrics(SM_XVIRTUALSCREEN);
    r.top = ::GetSystemMetrics(SM_YVIRTUALSCREEN);
    r.right = r.left + ::GetSystemMetrics(SM_CXVIRTUALSCREEN);
    r.bottom = r.top + ::GetSystemMetrics(SM_CYVIRTUALSCREEN);
    return r;
}

} // namespace

DesktopHost::~DesktopHost()
{
    Detach();
}

bool DesktopHost::Attach(HINSTANCE instance, HWND notifyHwnd, UINT msgUnexpectedDetach) noexcept
{
    Detach();

    notifyHwnd_ = notifyHwnd;
    msgUnexpectedDetach_ = msgUnexpectedDetach;

    if (!EnsureClassRegistered(instance))
    {
        return false;
    }

    if (!m1TestBrush_)
    {
        m1TestBrush_.Reset(::CreateSolidBrush(kM1SolidColor));
    }

    const DesktopSnapshot snapshot = CaptureDesktopSnapshot(/*triggerSplit=*/true);
    target_ = ResolveAttachTarget(snapshot);

    IPO_LOG_INFO(L"Desktop topology detected: %s (Progman=0x%p, parent=0x%p, insertAfter=0x%p, virtual=%ldx%ld @ %ld,%ld)",
                 TopologyName(target_.kind), static_cast<void*>(snapshot.progman),
                 static_cast<void*>(target_.parent), static_cast<void*>(target_.insertAfter),
                 snapshot.virtualScreen.right - snapshot.virtualScreen.left,
                 snapshot.virtualScreen.bottom - snapshot.virtualScreen.top,
                 snapshot.virtualScreen.left, snapshot.virtualScreen.top);

    DWORD exStyle = WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
    if (target_.needsLayeredChild)
    {
        exStyle |= WS_EX_LAYERED;
    }

    // Create as an invisible popup first; switch to WS_CHILD before SetParent per Win32 contract.
    const HWND hwnd = ::CreateWindowExW(exStyle, core::kWallpaperSurfaceClass, L"",
                                        WS_POPUP | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0, 0, 0, 0, nullptr,
                                        nullptr, instance, this);
    if (!hwnd)
    {
        IPO_LOG_ERROR(L"CreateWindowExW(WallpaperSurface) failed (error %lu)", ::GetLastError());
        target_ = {};
        return false;
    }

    if (target_.needsLayeredChild)
    {
        // Opaque layered child surface so DWM composites us inside WS_EX_NOREDIRECTIONBITMAP Progman.
        // When an external GPU renderer (M2+) owns presentation, start at alpha 0 so the first
        // decoded video frame cross-fades smoothly (240 ms) from the user's original wallpaper.
        const BYTE initialAlpha = externalRenderer_ ? 0 : 255;
        if (!::SetLayeredWindowAttributes(hwnd, 0, initialAlpha, LWA_ALPHA))
        {
            IPO_LOG_WARN(L"SetLayeredWindowAttributes failed (error %lu)", ::GetLastError());
        }
    }

    if (target_.parent != nullptr)
    {
        LONG_PTR style = ::GetWindowLongPtrW(hwnd, GWL_STYLE);
        style &= ~static_cast<LONG_PTR>(WS_POPUP);
        style |= static_cast<LONG_PTR>(WS_CHILD);
        ::SetWindowLongPtrW(hwnd, GWL_STYLE, style);

        ::SetLastError(0);
        const HWND prevParent = ::SetParent(hwnd, target_.parent);
        if (!prevParent && ::GetLastError() != 0)
        {
            IPO_LOG_ERROR(L"SetParent(0x%p -> 0x%p) failed (error %lu)", static_cast<void*>(hwnd),
                          static_cast<void*>(target_.parent), ::GetLastError());
            Detach();
            return false;
        }

        if (::GetParent(hwnd) != target_.parent)
        {
            IPO_LOG_ERROR(L"SetParent verification failed (expected 0x%p, got 0x%p)",
                          static_cast<void*>(target_.parent), static_cast<void*>(::GetParent(hwnd)));
            Detach();
            return false;
        }
    }

    if (!ApplyGeometry(snapshot.virtualScreen))
    {
        Detach();
        return false;
    }

    ::InvalidateRect(hwnd, nullptr, FALSE);
    return IsRealDesktopAttached();
}

void DesktopHost::Detach() noexcept
{
    const HWND oldParent = target_.parent;
    const HWND oldSurface = surface_.Get();

    if (oldSurface && ::IsWindow(oldSurface))
    {
        detaching_ = true;
        ::ShowWindow(oldSurface, SW_HIDE);
        surface_.Reset();
        detaching_ = false;
    }
    else
    {
        (void)surface_.Release();
    }

    target_ = {};

    // Ask the desktop host to repaint the untouched original wallpaper (never mutating Spotlight/Slideshow).
    if (oldParent && ::IsWindow(oldParent))
    {
        (void)::RedrawWindow(oldParent, nullptr, nullptr,
                             RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    }
}

bool DesktopHost::VerifyAndRepair(HINSTANCE instance, HWND notifyHwnd, UINT msgUnexpectedDetach) noexcept
{
    // If we are in fallback mode, check whether Explorer has recovered and a real host exists.
    if (target_.kind == TopologyKind::FallbackBottom || !IsAttached())
    {
        return Attach(instance, notifyHwnd, msgUnexpectedDetach);
    }

    // Verify parent and Z-order anchor are still alive and unchanged.
    if (target_.parent != nullptr && (!::IsWindow(target_.parent) || ::GetParent(surface_.Get()) != target_.parent))
    {
        IPO_LOG_WARN(L"Desktop parent lost; re-attaching");
        return Attach(instance, notifyHwnd, msgUnexpectedDetach);
    }

    if (target_.kind == TopologyKind::RaisedProgman && !::IsWindow(target_.insertAfter))
    {
        IPO_LOG_WARN(L"SHELLDLL_DefView anchor lost; re-attaching");
        return Attach(instance, notifyHwnd, msgUnexpectedDetach);
    }

    if (!IsZOrderValid())
    {
        IPO_LOG_INFO(L"Desktop Z-order drifted; restoring behind SHELLDLL_DefView");
        (void)ApplyGeometry(GetVirtualScreenRect());
    }
    else
    {
        UpdateBounds();
    }

    return IsRealDesktopAttached();
}

void DesktopHost::UpdateBounds() noexcept
{
    if (!IsAttached())
    {
        return;
    }
    (void)ApplyGeometry(GetVirtualScreenRect());
}

void DesktopHost::SetExternalRenderer(bool enabled) noexcept
{
    externalRenderer_ = enabled;
}

bool DesktopHost::IsAttached() const noexcept
{
    return surface_.IsValid() && ::IsWindow(surface_.Get()) != FALSE;
}

bool DesktopHost::IsRealDesktopAttached() const noexcept
{
    return IsAttached() &&
           (target_.kind == TopologyKind::RaisedProgman || target_.kind == TopologyKind::ClassicWorkerW);
}

bool DesktopHost::QuerySurfaceSize(UINT& width, UINT& height) const noexcept
{
    if (!IsAttached())
    {
        return false;
    }
    RECT rc{};
    if (!::GetClientRect(surface_.Get(), &rc))
    {
        return false;
    }
    const LONG w = rc.right - rc.left;
    const LONG h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0)
    {
        return false;
    }
    width = static_cast<UINT>(w);
    height = static_cast<UINT>(h);
    return true;
}

bool DesktopHost::EnsureClassRegistered(HINSTANCE instance) noexcept
{
    if (classRegistered_)
    {
        return true;
    }

    WNDCLASSEXW existing{};
    existing.cbSize = sizeof(existing);
    if (::GetClassInfoExW(instance, core::kWallpaperSurfaceClass, &existing))
    {
        classRegistered_ = true;
        return true;
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &DesktopHost::WndProc;
    wc.hInstance = instance;
    wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = core::kWallpaperSurfaceClass;

    if (!::RegisterClassExW(&wc))
    {
        IPO_LOG_ERROR(L"RegisterClassExW(WallpaperSurface) failed (error %lu)", ::GetLastError());
        return false;
    }
    classRegistered_ = true;
    return true;
}

bool DesktopHost::ApplyGeometry(const RECT& virtualScreen) noexcept
{
    if (!IsAttached())
    {
        return false;
    }

    RECT bounds = virtualScreen;
    if (target_.parent != nullptr)
    {
        POINT parentOrigin{0, 0};
        if (::ClientToScreen(target_.parent, &parentOrigin))
        {
            bounds = ComputeChildBounds(virtualScreen, parentOrigin);
        }
    }

    const int width = static_cast<int>(bounds.right - bounds.left);
    const int height = static_cast<int>(bounds.bottom - bounds.top);
    if (width <= 0 || height <= 0)
    {
        IPO_LOG_WARN(L"Ignoring empty virtual screen bounds (%dx%d)", width, height);
        return false;
    }

    HWND insertAfter = HWND_TOP;
    if (target_.kind == TopologyKind::RaisedProgman && target_.insertAfter && ::IsWindow(target_.insertAfter))
    {
        insertAfter = target_.insertAfter;
    }
    else if (target_.kind == TopologyKind::FallbackBottom)
    {
        insertAfter = HWND_BOTTOM;
    }

    const UINT flags = SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_FRAMECHANGED;
    if (!::SetWindowPos(surface_.Get(), insertAfter, static_cast<int>(bounds.left),
                        static_cast<int>(bounds.top), width, height, flags))
    {
        IPO_LOG_ERROR(L"SetWindowPos(WallpaperSurface) failed (error %lu)", ::GetLastError());
        return false;
    }
    return true;
}

bool DesktopHost::IsZOrderValid() const noexcept
{
    if (!IsAttached())
    {
        return false;
    }
    if (target_.kind != TopologyKind::RaisedProgman)
    {
        return true;
    }

    // In Raised Desktop, our surface must sit immediately after SHELLDLL_DefView
    // (above Progman's child WorkerW, below desktop icons).
    const HWND nextAfterDefView = ::GetWindow(target_.insertAfter, GW_HWNDNEXT);
    return nextAfterDefView == surface_.Get();
}

LRESULT CALLBACK DesktopHost::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) noexcept
{
    DesktopHost* self = nullptr;
    if (msg == WM_NCCREATE)
    {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        self = static_cast<DesktopHost*>(cs->lpCreateParams);
        ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->surface_.Reset(hwnd);
    }
    else
    {
        self = reinterpret_cast<DesktopHost*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self)
    {
        return self->HandleMessage(hwnd, msg, wParam, lParam);
    }
    return ::DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT DesktopHost::HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) noexcept
{
    switch (msg)
    {
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;

    case WM_NCHITTEST:
        // Never intercept clicks intended for desktop icons.
        return HTTRANSPARENT;

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT:
    {
        if (externalRenderer_)
        {
            ::ValidateRect(hwnd, nullptr);
            return 0;
        }
        PAINTSTRUCT ps{};
        if (const HDC hdc = ::BeginPaint(hwnd, &ps))
        {
            if (m1TestBrush_)
            {
                ::FillRect(hdc, &ps.rcPaint, m1TestBrush_.Get());
            }
            ::EndPaint(hwnd, &ps);
        }
        return 0;
    }

    case WM_WINDOWPOSCHANGING:
    {
        auto* wp = reinterpret_cast<WINDOWPOS*>(lParam);
        if (target_.kind == TopologyKind::FallbackBottom)
        {
            wp->hwndInsertAfter = HWND_BOTTOM;
        }
        else if (target_.kind == TopologyKind::RaisedProgman && target_.insertAfter &&
                 ::IsWindow(target_.insertAfter) && (wp->flags & SWP_NOZORDER) == 0)
        {
            wp->hwndInsertAfter = target_.insertAfter;
        }
        return 0;
    }

    case WM_NCDESTROY:
    {
        const bool unexpected = !detaching_;
        (void)surface_.Release();
        ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        if (unexpected)
        {
            target_ = {};
            IPO_LOG_WARN(L"WallpaperSurface destroyed unexpectedly (Explorer restart/crash?)");
            if (notifyHwnd_ && msgUnexpectedDetach_ != 0 && ::IsWindow(notifyHwnd_))
            {
                ::PostMessageW(notifyHwnd_, msgUnexpectedDetach_, 0, 0);
            }
        }
        break;
    }

    default:
        break;
    }
    return ::DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace ipotyva::desktop
