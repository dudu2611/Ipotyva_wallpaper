// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#include "display/MonitorManager.h"

#include <shellscalingapi.h>

#include <algorithm>
#include <tuple>

namespace ipotyva::display
{
namespace
{

const MonitorInfo* FindByDeviceName(const std::vector<MonitorInfo>& list, const std::wstring& name) noexcept
{
    for (const auto& m : list)
    {
        if (m.deviceName == name)
        {
            return &m;
        }
    }
    return nullptr;
}

BOOL CALLBACK EnumMonitorProc(HMONITOR hMonitor, HDC, LPRECT, LPARAM lParam) noexcept
{
    auto* monitors = reinterpret_cast<std::vector<MonitorInfo>*>(lParam);

    MONITORINFOEXW mi{};
    mi.cbSize = sizeof(mi);
    if (!::GetMonitorInfoW(hMonitor, &mi))
    {
        return TRUE;
    }

    const LONG width = mi.rcMonitor.right - mi.rcMonitor.left;
    const LONG height = mi.rcMonitor.bottom - mi.rcMonitor.top;
    if (width <= 0 || height <= 0)
    {
        return TRUE;
    }

    MonitorInfo info{};
    info.handle = hMonitor;
    info.deviceName = mi.szDevice;
    info.bounds = mi.rcMonitor;
    info.isPrimary = (mi.dwFlags & MONITORINFOF_PRIMARY) != 0;

    UINT dpiX = 96;
    UINT dpiY = 96;
    if (SUCCEEDED(::GetDpiForMonitor(hMonitor, MDT_EFFECTIVE_DPI, &dpiX, &dpiY)) && dpiX > 0 && dpiY > 0)
    {
        info.dpiX = dpiX;
        info.dpiY = dpiY;
    }

    try
    {
        monitors->push_back(std::move(info));
    }
    catch (...)
    {
        return FALSE;
    }
    return TRUE;
}

} // namespace

void SortMonitors(std::vector<MonitorInfo>& monitors) noexcept
{
    std::sort(monitors.begin(), monitors.end(), [](const MonitorInfo& a, const MonitorInfo& b) noexcept {
        return std::tuple(!a.isPrimary, a.bounds.left, a.bounds.top, a.deviceName) <
               std::tuple(!b.isPrimary, b.bounds.left, b.bounds.top, b.deviceName);
    });
}

MonitorDiff DiffMonitors(const std::vector<MonitorInfo>& previous, const std::vector<MonitorInfo>& current)
{
    MonitorDiff diff{};

    for (const auto& cur : current)
    {
        const MonitorInfo* prev = FindByDeviceName(previous, cur.deviceName);
        if (!prev)
        {
            diff.added.push_back(cur);
        }
        else if (!prev->SameGeometryAndDpi(cur))
        {
            diff.updated.push_back(cur);
        }
    }

    for (const auto& prev : previous)
    {
        if (!FindByDeviceName(current, prev.deviceName))
        {
            diff.removed.push_back(prev.deviceName);
        }
    }

    return diff;
}

std::vector<MonitorInfo> EnumerateMonitors()
{
    std::vector<MonitorInfo> monitors;
    (void)::EnumDisplayMonitors(nullptr, nullptr, &EnumMonitorProc, reinterpret_cast<LPARAM>(&monitors));
    SortMonitors(monitors);
    return monitors;
}

} // namespace ipotyva::display
