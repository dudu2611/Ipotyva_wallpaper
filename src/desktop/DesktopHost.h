// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
//
// Owns the wallpaper surface HWND and keeps it safely anchored behind the desktop icons
// across Explorer restarts, display layout changes, and Win10/Win11 desktop topologies.
#pragma once

#include "desktop/DesktopTopology.h"
#include "util/UniqueHandle.h"

#include <windows.h>

namespace ipotyva::desktop
{

struct GdiBrushTraits
{
    using Type = HBRUSH;
    static Type Invalid() noexcept { return nullptr; }
    static void Close(Type brush) noexcept { ::DeleteObject(brush); }
};

using UniqueBrush = util::UniqueResource<GdiBrushTraits>;

class DesktopHost
{
public:
    DesktopHost() = default;
    ~DesktopHost();

    DesktopHost(const DesktopHost&) = delete;
    DesktopHost& operator=(const DesktopHost&) = delete;

    // Probes the current desktop topology and attaches the wallpaper surface.
    // Returns true if attached to a real desktop host (RaisedProgman or ClassicWorkerW).
    // If Explorer is unavailable, falls back safely (FallbackBottom) and returns false so
    // the caller can schedule a backoff re-attach.
    [[nodiscard]] bool Attach(HINSTANCE instance, HWND notifyHwnd, UINT msgUnexpectedDetach) noexcept;

    // Detaches cleanly and triggers a non-destructive redraw of the original desktop wallpaper.
    void Detach() noexcept;

    // Verifies the surface is still alive, properly parented, correctly Z-ordered, and sized
    // to the virtual screen. Re-attaches automatically if needed.
    // Returns true if healthy and attached to a real desktop host.
    [[nodiscard]] bool VerifyAndRepair(HINSTANCE instance, HWND notifyHwnd, UINT msgUnexpectedDetach) noexcept;

    // Resizes/repositions the surface to match the current virtual screen (e.g. WM_DISPLAYCHANGE).
    void UpdateBounds() noexcept;

    // When true (M2+ Direct3D 11 swap chain), WM_PAINT skips GDI fill and simply validates the rect.
    void SetExternalRenderer(bool enabled) noexcept;

    [[nodiscard]] HWND SurfaceHwnd() const noexcept { return surface_.Get(); }
    [[nodiscard]] TopologyKind ActiveTopology() const noexcept { return target_.kind; }
    [[nodiscard]] bool IsAttached() const noexcept;
    [[nodiscard]] bool IsRealDesktopAttached() const noexcept;
    [[nodiscard]] bool IsLayeredSurface() const noexcept { return target_.needsLayeredChild; }
    [[nodiscard]] bool QuerySurfaceSize(UINT& width, UINT& height) const noexcept;

private:
    bool EnsureClassRegistered(HINSTANCE instance) noexcept;
    bool ApplyGeometry(const RECT& virtualScreen) noexcept;
    bool IsZOrderValid() const noexcept;

    LRESULT HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) noexcept;
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) noexcept;

    util::UniqueWindow surface_;
    UniqueBrush m1TestBrush_;
    AttachTarget target_{};
    HWND notifyHwnd_ = nullptr;
    UINT msgUnexpectedDetach_ = 0;
    bool classRegistered_ = false;
    bool detaching_ = false;
    bool externalRenderer_ = false;
};

} // namespace ipotyva::desktop
