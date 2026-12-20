// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
//
// Per-user Windows startup integration (HKCU\Software\Microsoft\Windows\CurrentVersion\Run).
// Never touches HKLM and never requires administrator privileges.
#pragma once

namespace ipotyva::sys
{

[[nodiscard]] bool IsAutostartEnabled() noexcept;
[[nodiscard]] bool SetAutostartEnabled(bool enabled) noexcept;

} // namespace ipotyva::sys
