// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#include "core/SingleInstance.h"

#include "core/Identifiers.h"
#include "diag/Log.h"

namespace ipotyva::core
{

bool SingleInstance::Acquire() noexcept
{
    mutex_.Reset(::CreateMutexW(nullptr, FALSE, kSingleInstanceMutex));
    const DWORD error = ::GetLastError();
    if (!mutex_)
    {
        // Could be a squatted object with a hostile DACL. Refuse to run blind.
        IPO_LOG_ERROR(L"CreateMutexW failed (error %lu)", error);
        return false;
    }
    return error != ERROR_ALREADY_EXISTS;
}

void SingleInstance::SignalExisting() noexcept
{
    if (const HWND existing = ::FindWindowW(kHostWindowClass, nullptr))
    {
        DWORD pid = 0;
        ::GetWindowThreadProcessId(existing, &pid);
        // Let the running instance take the foreground for its settings window.
        (void)::AllowSetForegroundWindow(pid);
        ::PostMessageW(existing, kMsgActivateExisting, 0, 0);
    }
}

} // namespace ipotyva::core
