// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#include "TestFramework.h"

#include "desktop/DesktopTopology.h"

#include <cstdint>

namespace
{

using namespace ipotyva::desktop;

HWND FakeHwnd(std::uintptr_t id) noexcept
{
    return reinterpret_cast<HWND>(id);
}

} // namespace

IPO_TEST(DesktopTopology_RaisedProgman_Win11_24H2_25H2_26H2)
{
    DesktopSnapshot snap{};
    snap.progman = FakeHwnd(0x10138);
    snap.progmanExStyle = WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW;
    snap.progmanDefView = FakeHwnd(0x1013C);
    snap.progmanDefViewExStyle = WS_EX_LAYERED;
    snap.progmanWorkerW = FakeHwnd(0x1017E);

    const AttachTarget target = ResolveAttachTarget(snap);
    IPO_CHECK(target.kind == TopologyKind::RaisedProgman);
    IPO_CHECK(target.parent == snap.progman);
    IPO_CHECK(target.insertAfter == snap.progmanDefView);
    IPO_CHECK(target.needsLayeredChild);
}

IPO_TEST(DesktopTopology_RaisedProgman_BeforeChildWorkerWCreated)
{
    DesktopSnapshot snap{};
    snap.progman = FakeHwnd(0x2000);
    snap.progmanExStyle = WS_EX_NOREDIRECTIONBITMAP;
    snap.progmanDefView = FakeHwnd(0x2004);
    snap.progmanDefViewExStyle = WS_EX_LAYERED;
    snap.progmanWorkerW = nullptr;

    const AttachTarget target = ResolveAttachTarget(snap);
    IPO_CHECK(target.kind == TopologyKind::RaisedProgman);
    IPO_CHECK(target.parent == snap.progman);
    IPO_CHECK(target.insertAfter == snap.progmanDefView);
    IPO_CHECK(target.needsLayeredChild);
}

IPO_TEST(DesktopTopology_ClassicWorkerW_Win10_Win11_23H2)
{
    DesktopSnapshot snap{};
    snap.progman = FakeHwnd(0x3000);
    snap.progmanExStyle = WS_EX_TOOLWINDOW;
    snap.classicDefViewParent = FakeHwnd(0x3010);
    snap.classicWorkerW = FakeHwnd(0x3020);

    const AttachTarget target = ResolveAttachTarget(snap);
    IPO_CHECK(target.kind == TopologyKind::ClassicWorkerW);
    IPO_CHECK(target.parent == snap.classicWorkerW);
    IPO_CHECK(target.insertAfter == nullptr);
    IPO_CHECK(!target.needsLayeredChild);
}

IPO_TEST(DesktopTopology_Win10_UnsplitProgman_NotMisclassifiedAsRaised)
{
    // On Win10 before 0x052C (or when animations are off), DefView is a direct child of Progman,
    // but Progman has no WS_EX_NOREDIRECTIONBITMAP, DefView is not layered, and there is no child WorkerW.
    DesktopSnapshot snap{};
    snap.progman = FakeHwnd(0x4000);
    snap.progmanExStyle = WS_EX_TOOLWINDOW;
    snap.progmanDefView = FakeHwnd(0x4004);
    snap.progmanDefViewExStyle = 0;

    const AttachTarget target = ResolveAttachTarget(snap);
    IPO_CHECK(target.kind == TopologyKind::FallbackBottom);
    IPO_CHECK(target.parent == nullptr);
    IPO_CHECK(target.insertAfter == HWND_BOTTOM);
    IPO_CHECK(!target.needsLayeredChild);
}

IPO_TEST(DesktopTopology_ExplorerMissing_FallsBackSafely)
{
    DesktopSnapshot snap{};
    const AttachTarget target = ResolveAttachTarget(snap);
    IPO_CHECK(target.kind == TopologyKind::FallbackBottom);
    IPO_CHECK(target.parent == nullptr);
    IPO_CHECK(target.insertAfter == HWND_BOTTOM);
}

IPO_TEST(DesktopTopology_PrefersRaisedOverStaleClassicHandles)
{
    DesktopSnapshot snap{};
    snap.progman = FakeHwnd(0x5000);
    snap.progmanExStyle = WS_EX_NOREDIRECTIONBITMAP;
    snap.progmanDefView = FakeHwnd(0x5004);
    snap.progmanDefViewExStyle = WS_EX_LAYERED;
    snap.progmanWorkerW = FakeHwnd(0x5008);
    snap.classicDefViewParent = FakeHwnd(0x5010);
    snap.classicWorkerW = FakeHwnd(0x5020);

    const AttachTarget target = ResolveAttachTarget(snap);
    IPO_CHECK(target.kind == TopologyKind::RaisedProgman);
    IPO_CHECK(target.parent == snap.progman);
}

IPO_TEST(ComputeChildBounds_SingleMonitorOriginZero)
{
    const RECT virtualScreen{0, 0, 1920, 1080};
    const RECT child = ComputeChildBounds(virtualScreen, POINT{0, 0});
    IPO_CHECK(child.left == 0);
    IPO_CHECK(child.top == 0);
    IPO_CHECK(child.right == 1920);
    IPO_CHECK(child.bottom == 1080);
}

IPO_TEST(ComputeChildBounds_NegativeVirtualScreenOrigin)
{
    // Left monitor (-1920, -360) + primary (0, 0..2560x1440); Progman sits at virtual origin (-1920, -360).
    const RECT virtualScreen{-1920, -360, 2560, 1440};
    const RECT child = ComputeChildBounds(virtualScreen, POINT{-1920, -360});
    IPO_CHECK(child.left == 0);
    IPO_CHECK(child.top == 0);
    IPO_CHECK(child.right == 4480);
    IPO_CHECK(child.bottom == 1800);
}

IPO_TEST(ComputeChildBounds_ParentOriginOffsetFromVirtualScreen)
{
    const RECT virtualScreen{-1920, 0, 1920, 1080};
    const RECT child = ComputeChildBounds(virtualScreen, POINT{0, 0});
    IPO_CHECK(child.left == -1920);
    IPO_CHECK(child.top == 0);
    IPO_CHECK(child.right == 1920);
    IPO_CHECK(child.bottom == 1080);
}
