// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#pragma once

#include "util/UniqueHandle.h"

namespace ipotyva::core
{

class SingleInstance
{
public:
    // Returns true if this process is the first instance in the current session.
    [[nodiscard]] bool Acquire() noexcept;

    // Asks the running instance to bring its settings window to the foreground.
    static void SignalExisting() noexcept;

private:
    util::UniqueHandle mutex_;
};

} // namespace ipotyva::core
