// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#pragma once

namespace ipotyva::sys
{

// Must be the very first call in wWinMain, before any LoadLibrary / COM activation.
// - Restricts DLL search to System32 (DLL planting / hijacking).
// - Terminates on heap corruption.
// - Applies process mitigation policies that are safe for D3D11 + Media Foundation.
// - Sets low process memory priority so foreground apps/games always win RAM priority.
// Never fails: each step is best effort and logged.
void ApplyProcessHardening() noexcept;

// Toggles Windows EcoQoS (PROCESS_POWER_THROTTLING_EXECUTION_SPEED) when Ipotyva is idle or paused,
// and restores normal QoS during active video playback so 60 fps / 4K presentation stays stutter-free.
void SetIdleEcoQos(bool enabled) noexcept;

} // namespace ipotyva::sys
