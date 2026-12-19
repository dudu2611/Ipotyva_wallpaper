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
// Replaced by Direct3D 11 swap chain rendering in M2+.
constexpr COLORREF kM1SolidColor = RGB(29, 117, 92);

} // namespace

DesktopHost::~DesktopHost()
{
    Detach();
}

bool DesktopHost::Attach(HINSTANCE instance, HWND notifyHwnd, UINT msgUnexpectedDetach,
                         const std::vector<display::MonitorInfo>& monitors) noexcept
{
    Detach();

    notifyHwnd_ = notifyHwnd;
    msgUnexpectedDetach_ = msgUnexpectedDetach;
    unexpectedDetachNotified_ = false;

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

    IPO_LOG_INFO(L"Desktop topology detected: %s (Progman=0x%p, parent=0x%p, insertAfter=0x%p, monitors=%zu)",
                 TopologyName(target_.kind), static_cast<void*>(snapshot.progman),
                 static_cast<void*>(target_.parent), static_cast<void*>(target_.insertAfter), monitors.size());

    if (monitors.empty())
    {
        IPO_LOG_WARN(L"No active monitors reported; waiting for display arrival");
        return false;
    }

    const POINT parentOrigin = QueryParentOrigin();
    HWND prevAnchor = (target_.kind == TopologyKind::RaisedProgman) ? target_.insertAfter : nullptr;

    try
    {
        surfaces_.reserve(monitors.size());
    }
    catch (...)
    {
        return false;
    }

    for (const auto& mon : monitors)
    {
        MonitorSurface surface{};
        if (!CreateSurfaceForMonitor(instance, mon, parentOrigin, prevAnchor, surface))
        {
            Detach();
            return false;
        }
        if (target_.kind == TopologyKind::RaisedProgman)
        {
            prevAnchor = surface.hwnd.Get();
        }
        try
        {
            surfaces_.push_back(std::move(surface));
        }
        catch (...)
        {
            Detach();
            return false;
        }
    }

    return IsRealDesktopAttached();
}

void DesktopHost::Detach() noexcept
{
    const HWND oldParent = target_.parent;

    detaching_ = true;
    for (auto& s : surfaces_)
    {
        if (s.hwnd && ::IsWindow(s.hwnd.Get()))
        {
            ::ShowWindow(s.hwnd.Get(), SW_HIDE);
            s.hwnd.Reset();
        }
        else
        {
            (void)s.hwnd.Release();
        }
    }
    surfaces_.clear();
    detaching_ = false;
    target_ = {};

    // Ask the desktop host to repaint the untouched original wallpaper (never mutating Spotlight/Slideshow).
    if (oldParent && ::IsWindow(oldParent))
    {
        (void)::RedrawWindow(oldParent, nullptr, nullptr,
                             RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    }
}

bool DesktopHost::ReconcileMonitors(HINSTANCE instance, HWND notifyHwnd, UINT msgUnexpectedDetach,
                                    const std::vector<display::MonitorInfo>& monitors,
                                    std::vector<util::UniqueWindow>& retiredOut) noexcept
{
    notifyHwnd_ = notifyHwnd;
    msgUnexpectedDetach_ = msgUnexpectedDetach;

    // If desktop host is unhealthy, unattached, or in FallbackBottom, perform a full re-attach
    // while deferring destruction of old HWNDs until caller drops their swap chains.
    if (!IsParentHealthy() || target_.kind == TopologyKind::FallbackBottom ||
        target_.kind == TopologyKind::None)
    {
        RetireAllSurfaces(retiredOut);
        target_ = {};
        return Attach(instance, notifyHwnd, msgUnexpectedDetach, monitors);
    }

    if (monitors.empty())
    {
        IPO_LOG_WARN(L"All monitors disconnected; retiring active surfaces");
        RetireAllSurfaces(retiredOut);
        return false;
    }

    const POINT parentOrigin = QueryParentOrigin();

    // Move existing surfaces into a temporary pool so we can reuse unchanged monitors in place.
    std::vector<MonitorSurface> pool = std::move(surfaces_);
    surfaces_.clear();

    HWND prevAnchor = (target_.kind == TopologyKind::RaisedProgman) ? target_.insertAfter : nullptr;
    bool allOk = true;

    for (const auto& mon : monitors)
    {
        // Look for an existing alive surface matching this display deviceName.
        MonitorSurface* match = nullptr;
        for (auto& existing : pool)
        {
            if (existing.hwnd && ::IsWindow(existing.hwnd.Get()) && existing.deviceName == mon.deviceName &&
                (target_.parent == nullptr || ::GetParent(existing.hwnd.Get()) == target_.parent))
            {
                match = &existing;
                break;
            }
        }

        if (match)
        {
            MonitorSurface reused = std::move(*match);
            reused.isPrimary = mon.isPrimary;
            if (!ApplySurfaceGeometry(reused.hwnd.Get(), mon.bounds, parentOrigin, prevAnchor))
            {
                allOk = false;
            }
            reused.monitorBounds = mon.bounds;
            if (target_.kind == TopologyKind::RaisedProgman)
            {
                prevAnchor = reused.hwnd.Get();
            }
            try
            {
                surfaces_.push_back(std::move(reused));
            }
            catch (...)
            {
                allOk = false;
            }
        }
        else
        {
            MonitorSurface created{};
            if (CreateSurfaceForMonitor(instance, mon, parentOrigin, prevAnchor, created))
            {
                if (target_.kind == TopologyKind::RaisedProgman)
                {
                    prevAnchor = created.hwnd.Get();
                }
                try
                {
                    surfaces_.push_back(std::move(created));
                }
                catch (...)
                {
                    allOk = false;
                }
            }
            else
            {
                allOk = false;
            }
        }
    }

    // Any remaining HWNDs in pool belong to removed monitors: hide immediately, destroy after swap chain drop.
    for (auto& unused : pool)
    {
        if (unused.hwnd)
        {
            if (::IsWindow(unused.hwnd.Get()))
            {
                ::ShowWindow(unused.hwnd.Get(), SW_HIDE);
            }
            try
            {
                retiredOut.push_back(std::move(unused.hwnd));
            }
            catch (...)
            {
                detaching_ = true;
                unused.hwnd.Reset();
                detaching_ = false;
            }
        }
    }

    return allOk && IsRealDesktopAttached();
}

void DesktopHost::FinalizeRetiredSurfaces(std::vector<util::UniqueWindow>& retired) noexcept
{
    if (retired.empty())
    {
        return;
    }

    detaching_ = true;
    for (auto& win : retired)
    {
        if (win && ::IsWindow(win.Get()))
        {
            ::ShowWindow(win.Get(), SW_HIDE);
            win.Reset();
        }
        else
        {
            (void)win.Release();
        }
    }
    retired.clear();
    detaching_ = false;

    if (target_.parent && ::IsWindow(target_.parent))
    {
        (void)::RedrawWindow(target_.parent, nullptr, nullptr,
                             RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
    }
}

bool DesktopHost::VerifyAndRepair(HINSTANCE instance, HWND notifyHwnd, UINT msgUnexpectedDetach,
                                  const std::vector<display::MonitorInfo>& monitors,
                                  std::vector<util::UniqueWindow>& retiredOut) noexcept
{
    if (!IsParentHealthy() || !IsAttached() || target_.kind == TopologyKind::FallbackBottom ||
        surfaces_.size() != monitors.size())
    {
        return ReconcileMonitors(instance, notifyHwnd, msgUnexpectedDetach, monitors, retiredOut);
    }

    // Check every monitor still matches deviceName, bounds, parent, and Z-order chain.
    bool needsRepair = !IsZOrderChainValid();
    if (!needsRepair)
    {
        for (std::size_t i = 0; i < monitors.size(); ++i)
        {
            const auto& s = surfaces_[i];
            const auto& m = monitors[i];
            if (s.deviceName != m.deviceName || !m.SameBounds(display::MonitorInfo{.bounds = s.monitorBounds}) ||
                (target_.parent != nullptr && ::GetParent(s.hwnd.Get()) != target_.parent))
            {
                needsRepair = true;
                break;
            }
        }
    }

    if (needsRepair)
    {
        IPO_LOG_INFO(L"Desktop layout or Z-order drifted; reconciling %zu monitor(s)", monitors.size());
        return ReconcileMonitors(instance, notifyHwnd, msgUnexpectedDetach, monitors, retiredOut);
    }

    return IsRealDesktopAttached();
}

std::vector<SurfaceInfo> DesktopHost::ActiveSurfaces() const
{
    std::vector<SurfaceInfo> out;
    out.reserve(surfaces_.size());
    for (const auto& s : surfaces_)
    {
        if (!s.hwnd || !::IsWindow(s.hwnd.Get()))
        {
            continue;
        }
        RECT rc{};
        if (!::GetClientRect(s.hwnd.Get(), &rc))
        {
            continue;
        }
        const LONG w = rc.right - rc.left;
        const LONG h = rc.bottom - rc.top;
        if (w <= 0 || h <= 0)
        {
            continue;
        }
        SurfaceInfo info{};
        info.deviceName = s.deviceName;
        info.hwnd = s.hwnd.Get();
        info.width = static_cast<UINT>(w);
        info.height = static_cast<UINT>(h);
        info.isLayered = target_.needsLayeredChild;
        info.isPrimary = s.isPrimary;
        out.push_back(std::move(info));
    }
    return out;
}

bool DesktopHost::IsAttached() const noexcept
{
    if (surfaces_.empty())
    {
        return false;
    }
    for (const auto& s : surfaces_)
    {
        if (!s.hwnd || !::IsWindow(s.hwnd.Get()))
        {
            return false;
        }
    }
    return true;
}

bool DesktopHost::IsRealDesktopAttached() const noexcept
{
    return IsAttached() &&
           (target_.kind == TopologyKind::RaisedProgman || target_.kind == TopologyKind::ClassicWorkerW);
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

bool DesktopHost::CreateSurfaceForMonitor(HINSTANCE instance, const display::MonitorInfo& monitor,
                                          POINT parentOrigin, HWND insertAfter,
                                          MonitorSurface& out) noexcept
{
    DWORD exStyle = WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE;
    if (target_.needsLayeredChild)
    {
        exStyle |= WS_EX_LAYERED;
    }

    const HWND hwnd = ::CreateWindowExW(exStyle, core::kWallpaperSurfaceClass, L"",
                                        WS_POPUP | WS_CLIPSIBLINGS | WS_CLIPCHILDREN, 0, 0, 0, 0, nullptr,
                                        nullptr, instance, this);
    if (!hwnd)
    {
        IPO_LOG_ERROR(L"CreateWindowExW(WallpaperSurface for %s) failed (error %lu)",
                      monitor.deviceName.c_str(), ::GetLastError());
        return false;
    }

    util::UniqueWindow owned{hwnd};

    if (target_.needsLayeredChild)
    {
        // External GPU renderer starts at alpha 0 and cross-fades 0 -> 255 over 240 ms on Frame 1.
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
        if ((!prevParent && ::GetLastError() != 0) || ::GetParent(hwnd) != target_.parent)
        {
            IPO_LOG_ERROR(L"SetParent(%s -> 0x%p) failed (error %lu)", monitor.deviceName.c_str(),
                          static_cast<void*>(target_.parent), ::GetLastError());
            detaching_ = true;
            owned.Reset();
            detaching_ = false;
            return false;
        }
    }

    if (!ApplySurfaceGeometry(hwnd, monitor.bounds, parentOrigin, insertAfter))
    {
        detaching_ = true;
        owned.Reset();
        detaching_ = false;
        return false;
    }

    ::InvalidateRect(hwnd, nullptr, FALSE);
    IPO_LOG_INFO(L"Attached monitor %s: %ldx%ld @ (%ld,%ld) DPI=%u (%u%%)%s", monitor.deviceName.c_str(),
                 monitor.Width(), monitor.Height(), monitor.bounds.left, monitor.bounds.top, monitor.dpiX,
                 monitor.ScalePercent(), monitor.isPrimary ? L" [primary]" : L"");

    out.deviceName = monitor.deviceName;
    out.monitorBounds = monitor.bounds;
    out.isPrimary = monitor.isPrimary;
    out.hwnd = std::move(owned);
    return true;
}

bool DesktopHost::ApplySurfaceGeometry(HWND hwnd, const RECT& monitorBounds, POINT parentOrigin,
                                       HWND insertAfter) noexcept
{
    if (!hwnd || !::IsWindow(hwnd))
    {
        return false;
    }

    const RECT bounds = target_.parent ? ComputeChildBounds(monitorBounds, parentOrigin) : monitorBounds;
    const int width = static_cast<int>(bounds.right - bounds.left);
    const int height = static_cast<int>(bounds.bottom - bounds.top);
    if (width <= 0 || height <= 0)
    {
        return false;
    }

    HWND anchor = HWND_TOP;
    if (target_.kind == TopologyKind::RaisedProgman && insertAfter && ::IsWindow(insertAfter))
    {
        anchor = insertAfter;
    }
    else if (target_.kind == TopologyKind::FallbackBottom)
    {
        anchor = HWND_BOTTOM;
    }

    const UINT flags = SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_FRAMECHANGED;
    if (!::SetWindowPos(hwnd, anchor, static_cast<int>(bounds.left), static_cast<int>(bounds.top), width,
                        height, flags))
    {
        IPO_LOG_ERROR(L"SetWindowPos(WallpaperSurface) failed (error %lu)", ::GetLastError());
        return false;
    }
    return true;
}

POINT DesktopHost::QueryParentOrigin() const noexcept
{
    POINT origin{0, 0};
    if (target_.parent && ::IsWindow(target_.parent))
    {
        (void)::ClientToScreen(target_.parent, &origin);
    }
    return origin;
}

bool DesktopHost::IsParentHealthy() const noexcept
{
    if (target_.kind == TopologyKind::None)
    {
        return false;
    }
    if (target_.parent != nullptr && !::IsWindow(target_.parent))
    {
        return false;
    }
    if (target_.kind == TopologyKind::RaisedProgman && !::IsWindow(target_.insertAfter))
    {
        return false;
    }
    return true;
}

bool DesktopHost::IsZOrderChainValid() const noexcept
{
    if (target_.kind != TopologyKind::RaisedProgman)
    {
        return true;
    }
    HWND expectedPrev = target_.insertAfter;
    for (const auto& s : surfaces_)
    {
        if (!expectedPrev || !::IsWindow(expectedPrev))
        {
            return false;
        }
        const HWND next = ::GetWindow(expectedPrev, GW_HWNDNEXT);
        if (next != s.hwnd.Get())
        {
            return false;
        }
        expectedPrev = s.hwnd.Get();
    }
    return true;
}

void DesktopHost::RetireAllSurfaces(std::vector<util::UniqueWindow>& retiredOut) noexcept
{
    for (auto& s : surfaces_)
    {
        if (s.hwnd)
        {
            if (::IsWindow(s.hwnd.Get()))
            {
                ::ShowWindow(s.hwnd.Get(), SW_HIDE);
            }
            try
            {
                retiredOut.push_back(std::move(s.hwnd));
            }
            catch (...)
            {
                detaching_ = true;
                s.hwnd.Reset();
                detaching_ = false;
            }
        }
    }
    surfaces_.clear();
}

LRESULT CALLBACK DesktopHost::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) noexcept
{
    DesktopHost* self = nullptr;
    if (msg == WM_NCCREATE)
    {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        self = static_cast<DesktopHost*>(cs->lpCreateParams);
        ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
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
        else if (target_.kind == TopologyKind::RaisedProgman && (wp->flags & SWP_NOZORDER) == 0)
        {
            HWND anchor = target_.insertAfter;
            for (std::size_t i = 0; i < surfaces_.size(); ++i)
            {
                if (surfaces_[i].hwnd.Get() == hwnd)
                {
                    if (i > 0)
                    {
                        anchor = surfaces_[i - 1].hwnd.Get();
                    }
                    break;
                }
            }
            if (anchor && ::IsWindow(anchor))
            {
                wp->hwndInsertAfter = anchor;
            }
        }
        return 0;
    }

    case WM_NCDESTROY:
    {
        const bool unexpected = !detaching_;
        ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        for (auto& s : surfaces_)
        {
            if (s.hwnd.Get() == hwnd)
            {
                (void)s.hwnd.Release();
                break;
            }
        }
        if (unexpected && !unexpectedDetachNotified_)
        {
            unexpectedDetachNotified_ = true;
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
