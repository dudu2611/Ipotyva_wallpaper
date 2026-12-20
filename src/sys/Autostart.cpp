// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#include "sys/Autostart.h"

#include "diag/Log.h"

#include <windows.h>

#include <string>

namespace ipotyva::sys
{
namespace
{

constexpr wchar_t kRunKeyPath[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunValueName[] = L"Ipotyva";

std::wstring BuildStartupCommand()
{
    std::wstring exePath(MAX_PATH, L'\0');
    for (;;)
    {
        const DWORD len = ::GetModuleFileNameW(nullptr, exePath.data(), static_cast<DWORD>(exePath.size()));
        if (len == 0)
        {
            return {};
        }
        if (len < exePath.size())
        {
            exePath.resize(len);
            break;
        }
        if (exePath.size() >= 32768)
        {
            return {};
        }
        exePath.resize(exePath.size() * 2);
    }

    std::wstring cmd;
    cmd.reserve(exePath.size() + 16);
    cmd.push_back(L'"');
    cmd += exePath;
    cmd += L"\" --minimized";
    return cmd;
}

} // namespace

bool IsAutostartEnabled() noexcept
{
    DWORD type = 0;
    DWORD cbData = 0;
    const LONG status = ::RegGetValueW(HKEY_CURRENT_USER, kRunKeyPath, kRunValueName, RRF_RT_REG_SZ, &type,
                                       nullptr, &cbData);
    return status == ERROR_SUCCESS && cbData > sizeof(wchar_t);
}

bool SetAutostartEnabled(bool enabled) noexcept
{
    if (!enabled)
    {
        const LONG status = ::RegDeleteKeyValueW(HKEY_CURRENT_USER, kRunKeyPath, kRunValueName);
        if (status != ERROR_SUCCESS && status != ERROR_FILE_NOT_FOUND)
        {
            IPO_LOG_ERROR(L"RegDeleteKeyValueW(Autostart) failed (%ld)", status);
            return false;
        }
        IPO_LOG_INFO(L"Autostart disabled");
        return true;
    }

    try
    {
        const std::wstring cmd = BuildStartupCommand();
        if (cmd.empty())
        {
            return false;
        }
        const DWORD cbData = static_cast<DWORD>((cmd.size() + 1) * sizeof(wchar_t));
        const LONG status = ::RegSetKeyValueW(HKEY_CURRENT_USER, kRunKeyPath, kRunValueName, REG_SZ,
                                              cmd.c_str(), cbData);
        if (status != ERROR_SUCCESS)
        {
            IPO_LOG_ERROR(L"RegSetKeyValueW(Autostart) failed (%ld)", status);
            return false;
        }
        IPO_LOG_INFO(L"Autostart enabled: %s", cmd.c_str());
        return true;
    }
    catch (...)
    {
        return false;
    }
}

} // namespace ipotyva::sys
