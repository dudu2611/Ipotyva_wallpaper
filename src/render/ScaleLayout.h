// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
//
// Pure video-to-target aspect scaling math (Fill, Fit, Stretch, Center).
// Produces the normalized source crop rect and pixel destination rect expected by
// IMFMediaEngine::TransferVideoFrame (GPU VideoProcessorBlt).
#pragma once

#include <windows.h>
#include <mfmediaengine.h>

#include <cstdint>
#include <optional>
#include <string_view>

namespace ipotyva::render
{

enum class ScaleMode
{
    Fill,    // Crop symmetrically to cover target with zero letterboxing and zero distortion (default)
    Fit,     // Preserve full video with letterboxing/pillarboxing
    Stretch, // Fill target ignoring aspect ratio
    Center,  // 1:1 native pixel size, centered (cropped if larger, bordered if smaller)
};

struct VideoRects
{
    MFVideoNormalizedRect source{0.0f, 0.0f, 1.0f, 1.0f};
    RECT destination{0, 0, 0, 0};
};

[[nodiscard]] VideoRects ComputeVideoRects(std::uint32_t videoWidth, std::uint32_t videoHeight,
                                           std::uint32_t targetWidth, std::uint32_t targetHeight,
                                           ScaleMode mode) noexcept;

[[nodiscard]] std::optional<ScaleMode> ParseScaleMode(std::wstring_view text) noexcept;
[[nodiscard]] const wchar_t* ScaleModeName(ScaleMode mode) noexcept;

} // namespace ipotyva::render
