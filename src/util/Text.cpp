// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#include "util/Text.h"

#include <windows.h>

#include <limits>

namespace ipotyva::util
{

std::optional<std::wstring> Utf8ToWide(std::string_view utf8)
{
    if (utf8.empty())
    {
        return std::wstring{};
    }
    if (utf8.size() > static_cast<size_t>((std::numeric_limits<int>::max)()))
    {
        return std::nullopt;
    }

    const int srcLen = static_cast<int>(utf8.size());
    const int needed = ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), srcLen, nullptr, 0);
    if (needed <= 0)
    {
        return std::nullopt;
    }

    std::wstring out(static_cast<size_t>(needed), L'\0');
    const int written =
        ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(), srcLen, out.data(), needed);
    if (written != needed)
    {
        return std::nullopt;
    }
    return out;
}

std::optional<std::string> WideToUtf8(std::wstring_view wide)
{
    if (wide.empty())
    {
        return std::string{};
    }
    if (wide.size() > static_cast<size_t>((std::numeric_limits<int>::max)()))
    {
        return std::nullopt;
    }

    const int srcLen = static_cast<int>(wide.size());
    const int needed =
        ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), srcLen, nullptr, 0, nullptr, nullptr);
    if (needed <= 0)
    {
        return std::nullopt;
    }

    std::string out(static_cast<size_t>(needed), '\0');
    const int written = ::WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide.data(), srcLen, out.data(),
                                              needed, nullptr, nullptr);
    if (written != needed)
    {
        return std::nullopt;
    }
    return out;
}

} // namespace ipotyva::util
