// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#include "config/Config.h"

#include "diag/Log.h"
#include "util/Text.h"
#include "util/UniqueHandle.h"

#include <windows.h>
#include <knownfolders.h>
#include <shlobj.h>

#include <algorithm>
#include <cctype>
#include <vector>

namespace ipotyva::config
{
namespace
{

constexpr std::size_t kMaxValueBytes = 4096;

std::string_view Trim(std::string_view s) noexcept
{
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n'))
    {
        s.remove_prefix(1);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n'))
    {
        s.remove_suffix(1);
    }
    return s;
}

std::string ToLowerAscii(std::string_view s)
{
    std::string out;
    out.reserve(s.size());
    for (const char ch : s)
    {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    }
    return out;
}

bool ParseBool(std::string_view value, bool fallback) noexcept
{
    if (value == "1" || value == "true" || value == "TRUE" || value == "yes" || value == "on")
    {
        return true;
    }
    if (value == "0" || value == "false" || value == "FALSE" || value == "no" || value == "off")
    {
        return false;
    }
    return fallback;
}

std::string SanitizeSingleLine(std::string_view utf8)
{
    std::string out;
    out.reserve(utf8.size());
    for (const char ch : utf8)
    {
        if (ch != '\r' && ch != '\n' && ch != '\0')
        {
            out.push_back(ch);
        }
    }
    return out;
}

} // namespace

AppConfig ParseConfigIni(std::string_view utf8)
{
    AppConfig cfg{};
    if (utf8.size() > kMaxConfigBytes)
    {
        utf8 = utf8.substr(0, kMaxConfigBytes);
    }

    // Strip optional UTF-8 BOM.
    if (utf8.size() >= 3 && static_cast<unsigned char>(utf8[0]) == 0xEF &&
        static_cast<unsigned char>(utf8[1]) == 0xBB && static_cast<unsigned char>(utf8[2]) == 0xBF)
    {
        utf8.remove_prefix(3);
    }

    std::string section;
    std::size_t pos = 0;
    while (pos < utf8.size())
    {
        const std::size_t nl = utf8.find('\n', pos);
        const std::string_view rawLine =
            (nl == std::string_view::npos) ? utf8.substr(pos) : utf8.substr(pos, nl - pos);
        pos = (nl == std::string_view::npos) ? utf8.size() : (nl + 1);

        const std::string_view line = Trim(rawLine);
        if (line.empty() || line.front() == ';' || line.front() == '#')
        {
            continue;
        }

        if (line.front() == '[' && line.back() == ']')
        {
            section = ToLowerAscii(Trim(line.substr(1, line.size() - 2)));
            continue;
        }

        const std::size_t eq = line.find('=');
        if (eq == std::string_view::npos)
        {
            continue;
        }

        const std::string key = ToLowerAscii(Trim(line.substr(0, eq)));
        std::string_view value = Trim(line.substr(eq + 1));
        if (value.size() > kMaxValueBytes)
        {
            continue;
        }

        if (section == "video")
        {
            if (key == "path")
            {
                if (const auto wide = util::Utf8ToWide(value))
                {
                    // Reject embedded NULs.
                    if (wide->find(L'\0') == std::wstring::npos)
                    {
                        cfg.videoPath = *wide;
                    }
                }
            }
            else if (key == "scale")
            {
                if (const auto wide = util::Utf8ToWide(value))
                {
                    if (const auto parsed = render::ParseScaleMode(*wide))
                    {
                        cfg.scaleMode = *parsed;
                    }
                }
            }
        }
        else if (section == "policy")
        {
            if (key == "pause_on_fullscreen")
            {
                cfg.policy.pauseOnFullscreen = ParseBool(value, cfg.policy.pauseOnFullscreen);
            }
            else if (key == "pause_on_maximized")
            {
                cfg.policy.pauseOnMaximized = ParseBool(value, cfg.policy.pauseOnMaximized);
            }
            else if (key == "pause_on_battery")
            {
                cfg.policy.pauseOnBattery = ParseBool(value, cfg.policy.pauseOnBattery);
            }
            else if (key == "pause_on_rdp")
            {
                cfg.policy.pauseOnRemoteSession = ParseBool(value, cfg.policy.pauseOnRemoteSession);
            }
        }
        else if (section == "ui")
        {
            if (key == "language")
            {
                if (const auto wide = util::Utf8ToWide(value))
                {
                    if (const auto parsed = i18n::ParseLanguage(*wide))
                    {
                        cfg.language = *parsed;
                    }
                }
            }
        }
    }

    return cfg;
}

std::string SerializeConfigIni(const AppConfig& cfg)
{
    std::string out;
    out.reserve(512);

    out += "; Ipotyva configuration (UTF-8)\n";
    out += "[video]\n";
    out += "path=";
    if (const auto utf8Path = util::WideToUtf8(cfg.videoPath))
    {
        out += SanitizeSingleLine(*utf8Path);
    }
    out += "\nscale=";
    if (const auto utf8Scale = util::WideToUtf8(render::ScaleModeName(cfg.scaleMode)))
    {
        out += *utf8Scale;
    }
    out += "\n\n[policy]\n";
    out += cfg.policy.pauseOnFullscreen ? "pause_on_fullscreen=1\n" : "pause_on_fullscreen=0\n";
    out += cfg.policy.pauseOnMaximized ? "pause_on_maximized=1\n" : "pause_on_maximized=0\n";
    out += cfg.policy.pauseOnBattery ? "pause_on_battery=1\n" : "pause_on_battery=0\n";
    out += cfg.policy.pauseOnRemoteSession ? "pause_on_rdp=1\n" : "pause_on_rdp=0\n";

    out += "\n[ui]\n";
    out += "language=";
    if (const auto utf8Lang = util::WideToUtf8(i18n::LanguageConfigValue(cfg.language)))
    {
        out += *utf8Lang;
    }
    out += "\n";
    return out;
}

std::wstring GetAppDataDir()
{
    PWSTR localAppData = nullptr;
    if (FAILED(::SHGetKnownFolderPath(FOLDERID_LocalAppData, KF_FLAG_CREATE, nullptr, &localAppData)) ||
        !localAppData)
    {
        return {};
    }
    std::wstring dir(localAppData);
    ::CoTaskMemFree(localAppData);

    dir += L"\\Ipotyva";
    (void)::CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

std::wstring GetConfigFilePath()
{
    std::wstring dir = GetAppDataDir();
    if (dir.empty())
    {
        return {};
    }
    dir += L"\\config.ini";
    return dir;
}

AppConfig LoadConfig()
{
    const std::wstring path = GetConfigFilePath();
    if (path.empty())
    {
        return {};
    }

    util::UniqueFile file{::CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                        FILE_ATTRIBUTE_NORMAL, nullptr)};
    if (!file)
    {
        return {};
    }

    LARGE_INTEGER fileSize{};
    if (!::GetFileSizeEx(file.Get(), &fileSize) || fileSize.QuadPart <= 0 ||
        static_cast<std::uint64_t>(fileSize.QuadPart) > kMaxConfigBytes)
    {
        IPO_LOG_WARN(L"Config file empty or exceeds safety limit (%lld bytes); using defaults",
                     fileSize.QuadPart);
        return {};
    }

    std::string buffer(static_cast<std::size_t>(fileSize.QuadPart), '\0');
    DWORD bytesRead = 0;
    if (!::ReadFile(file.Get(), buffer.data(), static_cast<DWORD>(buffer.size()), &bytesRead, nullptr))
    {
        IPO_LOG_WARN(L"Failed to read config file (error %lu)", ::GetLastError());
        return {};
    }
    buffer.resize(bytesRead);
    return ParseConfigIni(buffer);
}

bool SaveConfig(const AppConfig& cfg) noexcept
{
    try
    {
        const std::wstring path = GetConfigFilePath();
        if (path.empty())
        {
            return false;
        }
        const std::wstring tmpPath = path + L".tmp";
        const std::string data = SerializeConfigIni(cfg);

        {
            util::UniqueFile file{::CreateFileW(tmpPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                                FILE_ATTRIBUTE_NORMAL, nullptr)};
            if (!file)
            {
                IPO_LOG_ERROR(L"Failed to create temp config file (error %lu)", ::GetLastError());
                return false;
            }

            DWORD written = 0;
            if (!::WriteFile(file.Get(), data.data(), static_cast<DWORD>(data.size()), &written, nullptr) ||
                written != data.size())
            {
                IPO_LOG_ERROR(L"Failed to write temp config file (error %lu)", ::GetLastError());
                return false;
            }
            (void)::FlushFileBuffers(file.Get());
        }

        if (!::MoveFileExW(tmpPath.c_str(), path.c_str(),
                           MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        {
            IPO_LOG_ERROR(L"Atomic config replace failed (error %lu)", ::GetLastError());
            (void)::DeleteFileW(tmpPath.c_str());
            return false;
        }
        return true;
    }
    catch (...)
    {
        return false;
    }
}

} // namespace ipotyva::config
