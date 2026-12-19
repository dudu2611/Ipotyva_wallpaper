// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#include "TestFramework.h"

#include "display/MonitorManager.h"

namespace
{

using ipotyva::display::DiffMonitors;
using ipotyva::display::MonitorDiff;
using ipotyva::display::MonitorInfo;
using ipotyva::display::SortMonitors;

MonitorInfo MakeMonitor(const wchar_t* name, LONG l, LONG t, LONG r, LONG b, UINT dpi, bool primary)
{
    MonitorInfo m{};
    m.deviceName = name;
    m.bounds = {l, t, r, b};
    m.dpiX = dpi;
    m.dpiY = dpi;
    m.isPrimary = primary;
    return m;
}

} // namespace

IPO_TEST(MonitorManager_SortPrimaryFirstThenLeftToRight)
{
    std::vector<MonitorInfo> list = {
        MakeMonitor(L"\\\\.\\DISPLAY3", 2560, 0, 3640, 1920, 144, false),
        MakeMonitor(L"\\\\.\\DISPLAY2", -1920, 180, 0, 1260, 96, false),
        MakeMonitor(L"\\\\.\\DISPLAY1", 0, 0, 2560, 1440, 120, true),
    };

    SortMonitors(list);
    IPO_CHECK(list.size() == 3);
    IPO_CHECK(list[0].deviceName == L"\\\\.\\DISPLAY1");
    IPO_CHECK(list[1].deviceName == L"\\\\.\\DISPLAY2");
    IPO_CHECK(list[2].deviceName == L"\\\\.\\DISPLAY3");
}

IPO_TEST(MonitorManager_DiffNoChanges)
{
    const std::vector<MonitorInfo> prev = {
        MakeMonitor(L"\\\\.\\DISPLAY1", 0, 0, 1920, 1080, 96, true),
        MakeMonitor(L"\\\\.\\DISPLAY2", 1920, 0, 3840, 1080, 120, false),
    };
    const MonitorDiff diff = DiffMonitors(prev, prev);
    IPO_CHECK(!diff.HasChanges());
}

IPO_TEST(MonitorManager_DiffHotplugAddAndRemove)
{
    const std::vector<MonitorInfo> prev = {
        MakeMonitor(L"\\\\.\\DISPLAY1", 0, 0, 1920, 1080, 96, true),
        MakeMonitor(L"\\\\.\\DISPLAY2", 1920, 0, 3840, 1080, 96, false),
    };
    const std::vector<MonitorInfo> cur = {
        MakeMonitor(L"\\\\.\\DISPLAY1", 0, 0, 1920, 1080, 96, true),
        MakeMonitor(L"\\\\.\\DISPLAY3", -1080, -420, 0, 1500, 144, false),
    };

    const MonitorDiff diff = DiffMonitors(prev, cur);
    IPO_CHECK(diff.HasChanges());
    IPO_CHECK(diff.added.size() == 1 && diff.added[0].deviceName == L"\\\\.\\DISPLAY3");
    IPO_CHECK(diff.removed.size() == 1 && diff.removed[0] == L"\\\\.\\DISPLAY2");
    IPO_CHECK(diff.updated.empty());
}

IPO_TEST(MonitorManager_DiffResolutionAndDpiChange)
{
    const std::vector<MonitorInfo> prev = {
        MakeMonitor(L"\\\\.\\DISPLAY1", 0, 0, 1920, 1080, 96, true),
        MakeMonitor(L"\\\\.\\DISPLAY2", 1920, 0, 3840, 1080, 96, false),
    };
    const std::vector<MonitorInfo> cur = {
        MakeMonitor(L"\\\\.\\DISPLAY1", 0, 0, 2560, 1440, 120, true),
        MakeMonitor(L"\\\\.\\DISPLAY2", 2560, 0, 4480, 1080, 96, false),
    };

    const MonitorDiff diff = DiffMonitors(prev, cur);
    IPO_CHECK(diff.added.empty());
    IPO_CHECK(diff.removed.empty());
    IPO_CHECK(diff.updated.size() == 2);
}

IPO_TEST(MonitorManager_ScalePercentCommonDpis)
{
    IPO_CHECK(MakeMonitor(L"D", 0, 0, 1920, 1080, 96, true).ScalePercent() == 100);
    IPO_CHECK(MakeMonitor(L"D", 0, 0, 1920, 1080, 120, true).ScalePercent() == 125);
    IPO_CHECK(MakeMonitor(L"D", 0, 0, 1920, 1080, 144, true).ScalePercent() == 150);
    IPO_CHECK(MakeMonitor(L"D", 0, 0, 1920, 1080, 168, true).ScalePercent() == 175);
    IPO_CHECK(MakeMonitor(L"D", 0, 0, 1920, 1080, 192, true).ScalePercent() == 200);
}
