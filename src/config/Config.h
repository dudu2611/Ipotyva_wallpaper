// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
//
// Defensive UTF-8 INI configuration stored atomically in %LOCALAPPDATA%\Ipotyva\config.ini.
#pragma once

#include "i18n/Strings.h"
#include "policy/PolicyRules.h"
#include "render/ScaleLayout.h"

#include <string>
#include <string_view>

namespace ipotyva::config
{

inline constexpr std::size_t kMaxConfigBytes = 64 * 1024; // Hard cap against malformed/huge files

struct AppConfig
{
    std::wstring videoPath;
    render::ScaleMode scaleMode = render::ScaleMode::Fill;
    policy::PolicyConfig policy{};
    i18n::Language language = i18n::Language::Auto;
};

// Pure parser and serializer (unit-tested with valid, missing, and adversarial/malformed inputs).
[[nodiscard]] AppConfig ParseConfigIni(std::string_view utf8);
[[nodiscard]] std::string SerializeConfigIni(const AppConfig& cfg);

// Directory helpers (%LOCALAPPDATA%\Ipotyva).
[[nodiscard]] std::wstring GetAppDataDir();
[[nodiscard]] std::wstring GetConfigFilePath();

// Loads from disk (returns defaults if missing or unreadable).
[[nodiscard]] AppConfig LoadConfig();

// Writes atomically via temp file + FlushFileBuffers + MoveFileExW(MOVEFILE_REPLACE_EXISTING).
[[nodiscard]] bool SaveConfig(const AppConfig& cfg) noexcept;

} // namespace ipotyva::config
