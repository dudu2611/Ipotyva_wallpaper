// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
//
// UTF-8 <-> UTF-16 conversion. Strict: invalid input yields std::nullopt instead of
// silently inserting replacement characters.
#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace ipotyva::util
{

[[nodiscard]] std::optional<std::wstring> Utf8ToWide(std::string_view utf8);
[[nodiscard]] std::optional<std::string> WideToUtf8(std::wstring_view wide);

} // namespace ipotyva::util
