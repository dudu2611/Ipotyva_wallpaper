// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#include "sys/Hardening.h"

#include "diag/Log.h"

#include <windows.h>

namespace ipotyva::sys
{
namespace
{

template <typename Policy>
void SetMitigation(PROCESS_MITIGATION_POLICY kind, Policy& policy, const wchar_t* name) noexcept
{
    if (!::SetProcessMitigationPolicy(kind, &policy, sizeof(policy)))
    {
        IPO_LOG_WARN(L"Mitigation '%s' not applied (error %lu)", name, ::GetLastError());
    }
}

} // namespace

void ApplyProcessHardening() noexcept
{
    // 1) Heap corruption => immediate termination instead of exploitable state.
    (void)::HeapSetInformation(nullptr, HeapEnableTerminationOnCorruption, nullptr, 0);

    // 2) DLL search order: System32 only; remove the current directory from the search path.
    if (!::SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32))
    {
        IPO_LOG_WARN(L"SetDefaultDllDirectories failed (error %lu)", ::GetLastError());
    }
    (void)::SetDllDirectoryW(L"");
    (void)::SetSearchPathMode(BASE_SEARCH_PATH_ENABLE_SAFE_SEARCHMODE | BASE_SEARCH_PATH_PERMANENT);

    // 3) Image load policy: no DLLs from network shares or low-integrity locations.
    {
        PROCESS_MITIGATION_IMAGE_LOAD_POLICY policy{};
        policy.NoRemoteImages = 1;
        policy.NoLowMandatoryLabelImages = 1;
        policy.PreferSystem32Images = 1;
        SetMitigation(ProcessImageLoadPolicy, policy, L"ImageLoad");
    }

    // 4) Disable legacy extension points (AppInit_DLLs, legacy IMEs, global window hooks
    //    injecting into us, Winsock LSPs). TSF-based IMEs keep working.
    {
        PROCESS_MITIGATION_EXTENSION_POINT_DISABLE_POLICY policy{};
        policy.DisableExtensionPoints = 1;
        SetMitigation(ProcessExtensionPointDisablePolicy, policy, L"ExtensionPointDisable");
    }

    // 5) Low memory priority: foreground apps and games always take priority for RAM.
    {
        MEMORY_PRIORITY_INFORMATION memPrio{};
        memPrio.MemoryPriority = MEMORY_PRIORITY_LOW;
        if (!::SetProcessInformation(::GetCurrentProcess(), ProcessMemoryPriority, &memPrio, sizeof(memPrio)))
        {
            IPO_LOG_WARN(L"SetProcessInformation(ProcessMemoryPriority) failed (error %lu)", ::GetLastError());
        }
    }

#if defined(IPOTYVA_DEBUG)
    // 6) Debug only: crash loudly on invalid handle use so our own bugs surface early.
    //    Not enabled in Release because third-party GPU/codec DLLs may trip it.
    {
        PROCESS_MITIGATION_STRICT_HANDLE_CHECK_POLICY policy{};
        policy.RaiseExceptionOnInvalidHandleReference = 1;
        policy.HandleExceptionsPermanentlyEnabled = 1;
        SetMitigation(ProcessStrictHandleCheckPolicy, policy, L"StrictHandleCheck");
    }
#endif

    // Intentionally NOT enabled:
    //  - ProcessDynamicCodePolicy: user-mode GPU drivers JIT shader code.
    //  - ProcessSignaturePolicy (Microsoft-signed only): GPU drivers/codecs are vendor-signed.
}

void SetIdleEcoQos(bool enabled) noexcept
{
    PROCESS_POWER_THROTTLING_STATE throttling{};
    throttling.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    throttling.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
    throttling.StateMask = enabled ? PROCESS_POWER_THROTTLING_EXECUTION_SPEED : 0;
    (void)::SetProcessInformation(::GetCurrentProcess(), ProcessPowerThrottling, &throttling,
                                  sizeof(throttling));
}

} // namespace ipotyva::sys
