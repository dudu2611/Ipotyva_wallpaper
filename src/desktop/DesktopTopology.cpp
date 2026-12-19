// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#include "desktop/DesktopTopology.h"

#include "diag/Log.h"

namespace ipotyva::desktop
{
namespace
{

constexpr UINT kMsgSpawnWorkerW = 0x052C;
constexpr UINT kExplorerTimeoutMs = 1000;
constexpr LONG kMinDesktopDimension = 320;

// Verifies a top-level WorkerW candidate is actually Explorer's wallpaper layer and not one of
// the many hidden 136x39 utility WorkerW windows Windows keeps around.
bool IsValidClassicWallpaperWorker(HWND candidate, DWORD explorerPid) noexcept
{
    if (!candidate || !::IsWindow(candidate) || !::IsWindowVisible(candidate))
    {
        return false;
    }

    DWORD pid = 0;
    ::GetWindowThreadProcessId(candidate, &pid);
    if (explorerPid != 0 && pid != explorerPid)
    {
        return false;
    }

    // Must not itself host the desktop icons.
    if (::FindWindowExW(candidate, nullptr, L"SHELLDLL_DefView", nullptr) != nullptr)
    {
        return false;
    }

    RECT rect{};
    if (!::GetWindowRect(candidate, &rect))
    {
        return false;
    }
    const LONG width = rect.right - rect.left;
    const LONG height = rect.bottom - rect.top;
    return width >= kMinDesktopDimension && height >= kMinDesktopDimension;
}

struct ClassicSearchContext
{
    HWND progman = nullptr;
    DWORD explorerPid = 0;
    HWND defViewParent = nullptr;
    HWND wallpaperWorker = nullptr;
};

BOOL CALLBACK EnumTopLevelForClassic(HWND hwnd, LPARAM lParam) noexcept
{
    auto* ctx = reinterpret_cast<ClassicSearchContext*>(lParam);
    const HWND defView = ::FindWindowExW(hwnd, nullptr, L"SHELLDLL_DefView", nullptr);
    if (!defView)
    {
        return TRUE;
    }

    // If DefView is still directly under Progman, the classic split has not moved it to a
    // top-level WorkerW (either Raised Desktop or animations-disabled Win10).
    if (hwnd == ctx->progman)
    {
        return TRUE;
    }

    ctx->defViewParent = hwnd;

    // Walk top-level WorkerW siblings behind defViewParent in Z-order until we find
    // Explorer's visible full-desktop wallpaper WorkerW.
    HWND sibling = hwnd;
    while ((sibling = ::FindWindowExW(nullptr, sibling, L"WorkerW", nullptr)) != nullptr)
    {
        if (IsValidClassicWallpaperWorker(sibling, ctx->explorerPid))
        {
            ctx->wallpaperWorker = sibling;
            break;
        }
    }
    return FALSE; // Found the DefView host; stop enumerating.
}

void ProbeDesktopTree(DesktopSnapshot& snapshot, DWORD explorerPid) noexcept
{
    snapshot.progmanDefView = ::FindWindowExW(snapshot.progman, nullptr, L"SHELLDLL_DefView", nullptr);
    snapshot.progmanDefViewExStyle =
        snapshot.progmanDefView ? ::GetWindowLongPtrW(snapshot.progmanDefView, GWL_EXSTYLE) : 0;
    snapshot.progmanWorkerW = ::FindWindowExW(snapshot.progman, nullptr, L"WorkerW", nullptr);

    ClassicSearchContext ctx{};
    ctx.progman = snapshot.progman;
    ctx.explorerPid = explorerPid;
    ::EnumWindows(&EnumTopLevelForClassic, reinterpret_cast<LPARAM>(&ctx));
    snapshot.classicDefViewParent = ctx.defViewParent;
    snapshot.classicWorkerW = ctx.wallpaperWorker;
}

void TriggerWallpaperWorkerSplit(HWND progman) noexcept
{
    DWORD_PTR result = 0;
    // (0xD, 0x1) asks Explorer to raise/create the desktop wallpaper worker on Win10 & Win11.
    if (!::SendMessageTimeoutW(progman, kMsgSpawnWorkerW, 0x0000000D, 0x00000001,
                               SMTO_NORMAL | SMTO_ABORTIFHUNG, kExplorerTimeoutMs, &result))
    {
        IPO_LOG_WARN(L"SendMessageTimeoutW(Progman, 0x052C, 0xD, 0x1) failed (error %lu)", ::GetLastError());
    }
}

} // namespace

AttachTarget ResolveAttachTarget(const DesktopSnapshot& snapshot) noexcept
{
    AttachTarget target{};

    if (!snapshot.progman)
    {
        target.kind = TopologyKind::FallbackBottom;
        target.insertAfter = HWND_BOTTOM;
        return target;
    }

    // 1) Raised Desktop (Win11 24H2 / LTSC 2024 / 25H2 / 26H1 / 26H2+):
    //    Progman hosts SHELLDLL_DefView directly AND either already has a child WorkerW
    //    or has the Raised Desktop composition flags (WS_EX_NOREDIRECTIONBITMAP + layered DefView).
    const bool progmanNoRedirection = (snapshot.progmanExStyle & WS_EX_NOREDIRECTIONBITMAP) != 0;
    const bool defViewLayered = (snapshot.progmanDefViewExStyle & WS_EX_LAYERED) != 0;
    if (snapshot.progmanDefView && (snapshot.progmanWorkerW || (progmanNoRedirection && defViewLayered)))
    {
        target.kind = TopologyKind::RaisedProgman;
        target.parent = snapshot.progman;
        target.insertAfter = snapshot.progmanDefView;
        target.needsLayeredChild = true;
        return target;
    }

    // 2) Classic WorkerW (Win10..Win11 23H2):
    //    SHELLDLL_DefView was moved to a top-level WorkerW, and a visible Explorer WorkerW
    //    sits directly behind it in Z-order.
    if (snapshot.classicDefViewParent && snapshot.classicWorkerW)
    {
        target.kind = TopologyKind::ClassicWorkerW;
        target.parent = snapshot.classicWorkerW;
        target.insertAfter = nullptr;
        target.needsLayeredChild = false;
        return target;
    }

    // 3) Fallback: Explorer has not split (e.g. Win10 with desktop animations disabled) or
    //    an unrecognized shell layout is active.
    target.kind = TopologyKind::FallbackBottom;
    target.insertAfter = HWND_BOTTOM;
    return target;
}

RECT ComputeChildBounds(const RECT& virtualScreen, POINT parentOriginInScreen) noexcept
{
    RECT bounds{};
    bounds.left = virtualScreen.left - parentOriginInScreen.x;
    bounds.top = virtualScreen.top - parentOriginInScreen.y;
    bounds.right = virtualScreen.right - parentOriginInScreen.x;
    bounds.bottom = virtualScreen.bottom - parentOriginInScreen.y;
    return bounds;
}

DesktopSnapshot CaptureDesktopSnapshot(bool triggerSplit) noexcept
{
    DesktopSnapshot snapshot{};
    snapshot.virtualScreen.left = ::GetSystemMetrics(SM_XVIRTUALSCREEN);
    snapshot.virtualScreen.top = ::GetSystemMetrics(SM_YVIRTUALSCREEN);
    snapshot.virtualScreen.right = snapshot.virtualScreen.left + ::GetSystemMetrics(SM_CXVIRTUALSCREEN);
    snapshot.virtualScreen.bottom = snapshot.virtualScreen.top + ::GetSystemMetrics(SM_CYVIRTUALSCREEN);

    snapshot.progman = ::FindWindowW(L"Progman", nullptr);
    if (!snapshot.progman)
    {
        return snapshot;
    }

    snapshot.progmanExStyle = ::GetWindowLongPtrW(snapshot.progman, GWL_EXSTYLE);

    DWORD explorerPid = 0;
    ::GetWindowThreadProcessId(snapshot.progman, &explorerPid);

    ProbeDesktopTree(snapshot, explorerPid);

    // Only send 0x052C when requested AND not already resolved to a Raised or Classic desktop.
    if (triggerSplit && ResolveAttachTarget(snapshot).kind == TopologyKind::FallbackBottom)
    {
        TriggerWallpaperWorkerSplit(snapshot.progman);
        snapshot.progmanExStyle = ::GetWindowLongPtrW(snapshot.progman, GWL_EXSTYLE);
        ProbeDesktopTree(snapshot, explorerPid);

        // Some Win10 builds expect wParam=0, lParam=0 if (0xD, 0x1) did not split.
        if (ResolveAttachTarget(snapshot).kind == TopologyKind::FallbackBottom)
        {
            DWORD_PTR result = 0;
            (void)::SendMessageTimeoutW(snapshot.progman, kMsgSpawnWorkerW, 0, 0,
                                        SMTO_NORMAL | SMTO_ABORTIFHUNG, kExplorerTimeoutMs, &result);
            snapshot.progmanExStyle = ::GetWindowLongPtrW(snapshot.progman, GWL_EXSTYLE);
            ProbeDesktopTree(snapshot, explorerPid);
        }
    }

    return snapshot;
}

const wchar_t* TopologyName(TopologyKind kind) noexcept
{
    switch (kind)
    {
    case TopologyKind::None:
        return L"None";
    case TopologyKind::RaisedProgman:
        return L"RaisedProgman (Win11 24H2+)";
    case TopologyKind::ClassicWorkerW:
        return L"ClassicWorkerW (Win10/Win11 <=23H2)";
    case TopologyKind::FallbackBottom:
        return L"FallbackBottom";
    }
    return L"Unknown";
}

} // namespace ipotyva::desktop
