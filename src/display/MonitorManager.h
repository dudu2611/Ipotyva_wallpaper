// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
//
// Physical monitor enumeration (PerMonitorV2 aware) and deterministic hotplug diffing.
#pragma once

#include <windows.h>

#include <string>
#include <vector>

namespace ipotyva::display
{

struct MonitorInfo
{
    HMONITOR handle = nullptr;
    std::wstring deviceName; // Stable Windows display device name, e.g. "\\.\DISPLAY1"
    RECT bounds{};           // Physical pixel bounds in virtual screen space (may be negative)
    UINT dpiX = 96;
    UINT dpiY = 96;
    bool isPrimary = false;

    [[nodiscard]] LONG Width() const noexcept { return bounds.right - bounds.left; }
    [[nodiscard]] LONG Height() const noexcept { return bounds.bottom - bounds.top; }
    [[nodiscard]] UINT ScalePercent() const noexcept { return static_cast<UINT>(::MulDiv(static_cast<int>(dpiX), 100, 96)); }

    [[nodiscard]] bool SameBounds(const MonitorInfo& other) const noexcept
    {
        return bounds.left == other.bounds.left && bounds.top == other.bounds.top &&
               bounds.right == other.bounds.right && bounds.bottom == other.bounds.bottom;
    }

    [[nodiscard]] bool SameGeometryAndDpi(const MonitorInfo& other) const noexcept
    {
        return SameBounds(other) && dpiX == other.dpiX && dpiY == other.dpiY && isPrimary == other.isPrimary;
    }
};

struct MonitorDiff
{
    std::vector<MonitorInfo> added;
    std::vector<MonitorInfo> updated; // Same deviceName, changed bounds / DPI / primary flag
    std::vector<std::wstring> removed;

    [[nodiscard]] bool HasChanges() const noexcept
    {
        return !added.empty() || !updated.empty() || !removed.empty();
    }
};

// Sorts monitors deterministically: primary first, then left-to-right, top-to-bottom, deviceName.
void SortMonitors(std::vector<MonitorInfo>& monitors) noexcept;

// Pure diff between two monitor lists keyed by deviceName.
[[nodiscard]] MonitorDiff DiffMonitors(const std::vector<MonitorInfo>& previous,
                                       const std::vector<MonitorInfo>& current);

// Enumerates all active non-empty physical displays with per-monitor DPI.
[[nodiscard]] std::vector<MonitorInfo> EnumerateMonitors();

} // namespace ipotyva::display
