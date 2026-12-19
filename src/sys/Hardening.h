// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#pragma once

namespace ipotyva::sys
{

// Must be the very first call in wWinMain, before any LoadLibrary / COM activation.
// - Restricts DLL search to System32 (DLL planting / hijacking).
// - Terminates on heap corruption.
// - Applies process mitigation policies that are safe for D3D11 + Media Foundation.
// Never fails: each step is best effort and logged.
void ApplyProcessHardening() noexcept;

} // namespace ipotyva::sys
