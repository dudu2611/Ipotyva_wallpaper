// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#include "render/ScaleLayout.h"

#include <algorithm>
#include <cmath>
#include <cwctype>

namespace ipotyva::render
{
namespace
{

bool EqualsIgnoreCase(std::wstring_view a, std::wstring_view b) noexcept
{
    if (a.size() != b.size())
    {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        if (std::towlower(a[i]) != std::towlower(b[i]))
        {
            return false;
        }
    }
    return true;
}

} // namespace

VideoRects ComputeVideoRects(std::uint32_t videoWidth, std::uint32_t videoHeight, std::uint32_t targetWidth,
                             std::uint32_t targetHeight, ScaleMode mode) noexcept
{
    VideoRects out{};
    if (videoWidth == 0 || videoHeight == 0 || targetWidth == 0 || targetHeight == 0)
    {
        return out;
    }

    const double vw = static_cast<double>(videoWidth);
    const double vh = static_cast<double>(videoHeight);
    const double tw = static_cast<double>(targetWidth);
    const double th = static_cast<double>(targetHeight);
    const double videoAspect = vw / vh;
    const double targetAspect = tw / th;

    switch (mode)
    {
    case ScaleMode::Fill:
        out.destination = {0, 0, static_cast<LONG>(targetWidth), static_cast<LONG>(targetHeight)};
        if (videoAspect > targetAspect)
        {
            // Video is wider than target: crop left and right equally.
            const float visibleWidth = static_cast<float>(std::clamp(targetAspect / videoAspect, 0.0, 1.0));
            const float margin = (1.0f - visibleWidth) * 0.5f;
            out.source = {margin, 0.0f, 1.0f - margin, 1.0f};
        }
        else if (videoAspect < targetAspect)
        {
            // Video is taller than target: crop top and bottom equally.
            const float visibleHeight = static_cast<float>(std::clamp(videoAspect / targetAspect, 0.0, 1.0));
            const float margin = (1.0f - visibleHeight) * 0.5f;
            out.source = {0.0f, margin, 1.0f, 1.0f - margin};
        }
        break;

    case ScaleMode::Fit:
        out.source = {0.0f, 0.0f, 1.0f, 1.0f};
        if (videoAspect > targetAspect)
        {
            const auto scaledH = static_cast<LONG>(std::lround(tw / videoAspect));
            const LONG top = (static_cast<LONG>(targetHeight) - scaledH) / 2;
            out.destination = {0, top, static_cast<LONG>(targetWidth), top + scaledH};
        }
        else if (videoAspect < targetAspect)
        {
            const auto scaledW = static_cast<LONG>(std::lround(th * videoAspect));
            const LONG left = (static_cast<LONG>(targetWidth) - scaledW) / 2;
            out.destination = {left, 0, left + scaledW, static_cast<LONG>(targetHeight)};
        }
        else
        {
            out.destination = {0, 0, static_cast<LONG>(targetWidth), static_cast<LONG>(targetHeight)};
        }
        break;

    case ScaleMode::Stretch:
        out.source = {0.0f, 0.0f, 1.0f, 1.0f};
        out.destination = {0, 0, static_cast<LONG>(targetWidth), static_cast<LONG>(targetHeight)};
        break;

    case ScaleMode::Center:
        if (videoWidth <= targetWidth)
        {
            const LONG left = static_cast<LONG>((targetWidth - videoWidth) / 2);
            out.source.left = 0.0f;
            out.source.right = 1.0f;
            out.destination.left = left;
            out.destination.right = left + static_cast<LONG>(videoWidth);
        }
        else
        {
            const float visible = static_cast<float>(tw / vw);
            const float margin = (1.0f - visible) * 0.5f;
            out.source.left = margin;
            out.source.right = 1.0f - margin;
            out.destination.left = 0;
            out.destination.right = static_cast<LONG>(targetWidth);
        }

        if (videoHeight <= targetHeight)
        {
            const LONG top = static_cast<LONG>((targetHeight - videoHeight) / 2);
            out.source.top = 0.0f;
            out.source.bottom = 1.0f;
            out.destination.top = top;
            out.destination.bottom = top + static_cast<LONG>(videoHeight);
        }
        else
        {
            const float visible = static_cast<float>(th / vh);
            const float margin = (1.0f - visible) * 0.5f;
            out.source.top = margin;
            out.source.bottom = 1.0f - margin;
            out.destination.top = 0;
            out.destination.bottom = static_cast<LONG>(targetHeight);
        }
        break;
    }

    return out;
}

std::optional<ScaleMode> ParseScaleMode(std::wstring_view text) noexcept
{
    if (EqualsIgnoreCase(text, L"fill"))
    {
        return ScaleMode::Fill;
    }
    if (EqualsIgnoreCase(text, L"fit"))
    {
        return ScaleMode::Fit;
    }
    if (EqualsIgnoreCase(text, L"stretch"))
    {
        return ScaleMode::Stretch;
    }
    if (EqualsIgnoreCase(text, L"center"))
    {
        return ScaleMode::Center;
    }
    return std::nullopt;
}

const wchar_t* ScaleModeName(ScaleMode mode) noexcept
{
    switch (mode)
    {
    case ScaleMode::Fill:
        return L"fill";
    case ScaleMode::Fit:
        return L"fit";
    case ScaleMode::Stretch:
        return L"stretch";
    case ScaleMode::Center:
        return L"center";
    }
    return L"fill";
}

} // namespace ipotyva::render
