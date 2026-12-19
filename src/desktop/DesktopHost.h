// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
//
// Owns one wallpaper surface HWND per active physical monitor and keeps all surfaces anchored
// behind desktop icons across Explorer restarts, monitor hotplug, DPI changes, and Win10/11 layouts.
#pragma once

#include "desktop/DesktopTopology.h"
#include "display/MonitorManager.h"
#include "util/UniqueHandle.h"

#include <windows.h>

#include <string>
#include <vector>

namespace ipotyva::desktop
{

struct GdiBrushTraits
{
    using Type = HBRUSH;
    static Type Invalid() noexcept { return nullptr; }
    static void Close(Type brush) noexcept { ::DeleteObject(brush); }
};

using UniqueBrush = util::UniqueResource<GdiBrushTraits>;

struct SurfaceInfo
{
    std::wstring deviceName;
    HWND hwnd = nullptr;
    UINT width = 0;
    UINT height = 0;
    bool isLayered = false;
    bool isPrimary = false;
};

class DesktopHost
{
public:
    DesktopHost() = default;
    ~DesktopHost();

    DesktopHost(const DesktopHost&) = delete;
    DesktopHost& operator=(const DesktopHost&) = delete;

    // Probes desktop topology and creates one surface per monitor.
    // Returns true if attached to a real desktop host (RaisedProgman or ClassicWorkerW) and
    // at least one monitor surface is active.
    [[nodiscard]] bool Attach(HINSTANCE instance, HWND notifyHwnd, UINT msgUnexpectedDetach,
                              const std::vector<display::MonitorInfo>& monitors) noexcept;

    // Detaches and destroys all surfaces immediately, repainting the original wallpaper cleanly.
    // Callers MUST ensure no DXGI swap chains still reference any surface HWND beforehand.
    void Detach() noexcept;

    // Incrementally reconciles surfaces against the updated monitor list without flickering
    // unchanged monitors. Any removed/replaced HWNDs are hidden and placed into retiredOut
    // so the caller can release their DXGI swap chains BEFORE calling FinalizeRetiredSurfaces().
    [[nodiscard]] bool ReconcileMonitors(HINSTANCE instance, HWND notifyHwnd, UINT msgUnexpectedDetach,
                                         const std::vector<display::MonitorInfo>& monitors,
                                         std::vector<util::UniqueWindow>& retiredOut) noexcept;

    // Destroys HWNDs previously retired by ReconcileMonitors() once their swap chains are gone.
    void FinalizeRetiredSurfaces(std::vector<util::UniqueWindow>& retired) noexcept;

    // Verifies parent health and Z-order chain, reconciling against current monitors if needed.
    [[nodiscard]] bool VerifyAndRepair(HINSTANCE instance, HWND notifyHwnd, UINT msgUnexpectedDetach,
                                       const std::vector<display::MonitorInfo>& monitors,
                                       std::vector<util::UniqueWindow>& retiredOut) noexcept;

    // When true (M2+ Direct3D 11 swap chains), WM_PAINT skips GDI fill and validates the rect,
    // and newly created layered surfaces start at alpha 0 for the 240 ms ease-out fade-in.
    void SetExternalRenderer(bool enabled) noexcept { externalRenderer_ = enabled; }

    [[nodiscard]] std::vector<SurfaceInfo> ActiveSurfaces() const;
    [[nodiscard]] TopologyKind ActiveTopology() const noexcept { return target_.kind; }
    [[nodiscard]] bool IsAttached() const noexcept;
    [[nodiscard]] bool IsRealDesktopAttached() const noexcept;

private:
    struct MonitorSurface
    {
        std::wstring deviceName;
        RECT monitorBounds{};
        bool isPrimary = false;
        util::UniqueWindow hwnd;
    };

    bool EnsureClassRegistered(HINSTANCE instance) noexcept;
    bool CreateSurfaceForMonitor(HINSTANCE instance, const display::MonitorInfo& monitor, POINT parentOrigin,
                                 HWND insertAfter, MonitorSurface& out) noexcept;
    bool ApplySurfaceGeometry(HWND hwnd, const RECT& monitorBounds, POINT parentOrigin,
                              HWND insertAfter) noexcept;
    POINT QueryParentOrigin() const noexcept;
    bool IsParentHealthy() const noexcept;
    bool IsZOrderChainValid() const noexcept;
    void RetireAllSurfaces(std::vector<util::UniqueWindow>& retiredOut) noexcept;

    LRESULT HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) noexcept;
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) noexcept;

    std::vector<MonitorSurface> surfaces_;
    UniqueBrush m1TestBrush_;
    AttachTarget target_{};
    HWND notifyHwnd_ = nullptr;
    UINT msgUnexpectedDetach_ = 0;
    bool classRegistered_ = false;
    bool detaching_ = false;
    bool unexpectedDetachNotified_ = false;
    bool externalRenderer_ = false;
};

} // namespace ipotyva::desktop
