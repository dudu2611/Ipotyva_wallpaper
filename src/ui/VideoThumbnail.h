// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
//
// Extracts static video metadata (resolution, FPS, codec, file size) and a single pre-scaled
// BGRA preview frame for the Settings window using dynamically loaded mfreadwrite.dll.
// Keeps Settings UI GPU usage at 0% (no second playback decoder).
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace ipotyva::ui
{

struct VideoMetadata
{
    std::wstring fileName;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    double fps = 0.0;
    std::wstring codec;
    std::uint64_t fileSizeBytes = 0;

    // Pre-scaled 32-bit BGRA preview image (alpha = 255), empty if frame decode unavailable.
    std::uint32_t thumbWidth = 0;
    std::uint32_t thumbHeight = 0;
    std::vector<std::uint8_t> thumbBgra;
    bool valid = false;
};

[[nodiscard]] VideoMetadata ExtractVideoMetadataAndThumbnail(std::wstring_view filePath);

// Formats e.g. "1920×1080 · 30 fps · H.264 · 14,2 MB" (localized decimal separator).
[[nodiscard]] std::wstring FormatVideoMetadataLine(const VideoMetadata& meta, bool portugueseDecimal);

} // namespace ipotyva::ui
