// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
//
// Runtime detection of the Windows desktop window hierarchy.
// Supports both classic WorkerW (Win10..Win11 23H2) and Raised Desktop (Win11 24H2/LTSC 2024/25H2/26H1/26H2+)
// purely by inspecting live window topology — never by hardcoding OS build numbers.
#pragma once

#include <windows.h>

namespace ipotyva::desktop
{

enum class TopologyKind
{
    None,
    // Win11 24H2+ (Raised Desktop): Progman has WS_EX_NOREDIRECTIONBITMAP,
    // SHELLDLL_DefView is a WS_EX_LAYERED child of Progman, and a child WorkerW sits below it.
    // Our surface attaches as a WS_EX_LAYERED child of Progman, placed right after SHELLDLL_DefView.
    RaisedProgman,
    // Win10..Win11 23H2 (Classic): after Progman receives 0x052C, SHELLDLL_DefView lives inside
    // a top-level WorkerW and a sibling visible WorkerW sits behind it for wallpaper drawing.
    ClassicWorkerW,
    // Safe fallback if Explorer is unavailable or an unknown future shell layout is encountered:
    // unparented tool window locked to HWND_BOTTOM.
    FallbackBottom,
};

// Pure data snapshot of the desktop window tree, separated from Win32 calls so topology
// resolution can be exhaustively unit-tested without touching the live shell.
struct DesktopSnapshot
{
    HWND progman = nullptr;
    LONG_PTR progmanExStyle = 0;

    HWND progmanDefView = nullptr;
    LONG_PTR progmanDefViewExStyle = 0;
    HWND progmanWorkerW = nullptr;

    HWND classicDefViewParent = nullptr;
    HWND classicWorkerW = nullptr;

    RECT virtualScreen{};
};

struct AttachTarget
{
    TopologyKind kind = TopologyKind::None;
    HWND parent = nullptr;      // Parent HWND for WS_CHILD attachment (nullptr for FallbackBottom)
    HWND insertAfter = nullptr; // Z-order anchor (DefView for RaisedProgman, HWND_BOTTOM for Fallback)
    bool needsLayeredChild = false;
};

// Pure decision function: maps a captured desktop snapshot to the safest attachment target.
[[nodiscard]] AttachTarget ResolveAttachTarget(const DesktopSnapshot& snapshot) noexcept;

// Pure coordinate helper: converts virtual-screen bounds into parent-client coordinates.
[[nodiscard]] RECT ComputeChildBounds(const RECT& virtualScreen, POINT parentOriginInScreen) noexcept;

// Inspects the live desktop window hierarchy. When triggerSplit is true, sends the undocumented
// 0x052C message to Progman with a bounded timeout (SMTO_ABORTIFHUNG) so a hung Explorer never blocks us.
[[nodiscard]] DesktopSnapshot CaptureDesktopSnapshot(bool triggerSplit) noexcept;

[[nodiscard]] const wchar_t* TopologyName(TopologyKind kind) noexcept;

} // namespace ipotyva::desktop
