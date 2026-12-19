// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#include "TestFramework.h"

#include "render/ScaleLayout.h"

#include <cmath>

namespace
{

using namespace ipotyva::render;

bool Approx(float a, float b, float eps = 1e-4f) noexcept
{
    return std::fabs(a - b) <= eps;
}

} // namespace

IPO_TEST(ScaleLayout_Fill_ExactAspect)
{
    const VideoRects r = ComputeVideoRects(1920, 1080, 3840, 2160, ScaleMode::Fill);
    IPO_CHECK(Approx(r.source.left, 0.0f));
    IPO_CHECK(Approx(r.source.top, 0.0f));
    IPO_CHECK(Approx(r.source.right, 1.0f));
    IPO_CHECK(Approx(r.source.bottom, 1.0f));
    IPO_CHECK(r.destination.left == 0 && r.destination.top == 0);
    IPO_CHECK(r.destination.right == 3840 && r.destination.bottom == 2160);
}

IPO_TEST(ScaleLayout_Fill_WiderVideoCropsHorizontally)
{
    // 2:1 video on 1:1 target => visible width is 0.5, cropped 0.25 on each side.
    const VideoRects r = ComputeVideoRects(2000, 1000, 1000, 1000, ScaleMode::Fill);
    IPO_CHECK(Approx(r.source.left, 0.25f));
    IPO_CHECK(Approx(r.source.right, 0.75f));
    IPO_CHECK(Approx(r.source.top, 0.0f));
    IPO_CHECK(Approx(r.source.bottom, 1.0f));
    IPO_CHECK(r.destination.right == 1000 && r.destination.bottom == 1000);
}

IPO_TEST(ScaleLayout_Fill_TallerVideoCropsVertically)
{
    // 1:2 portrait video on 1:1 target => visible height is 0.5, cropped 0.25 top/bottom.
    const VideoRects r = ComputeVideoRects(1000, 2000, 1000, 1000, ScaleMode::Fill);
    IPO_CHECK(Approx(r.source.left, 0.0f));
    IPO_CHECK(Approx(r.source.right, 1.0f));
    IPO_CHECK(Approx(r.source.top, 0.25f));
    IPO_CHECK(Approx(r.source.bottom, 0.75f));
}

IPO_TEST(ScaleLayout_Fit_LetterboxAndPillarbox)
{
    // 2:1 video inside 1000x1000 => 1000x500 centered vertically (top=250, bottom=750).
    const VideoRects letterbox = ComputeVideoRects(2000, 1000, 1000, 1000, ScaleMode::Fit);
    IPO_CHECK(Approx(letterbox.source.left, 0.0f) && Approx(letterbox.source.right, 1.0f));
    IPO_CHECK(letterbox.destination.left == 0 && letterbox.destination.right == 1000);
    IPO_CHECK(letterbox.destination.top == 250 && letterbox.destination.bottom == 750);

    // 1:2 video inside 1000x1000 => 500x1000 centered horizontally (left=250, right=750).
    const VideoRects pillarbox = ComputeVideoRects(1000, 2000, 1000, 1000, ScaleMode::Fit);
    IPO_CHECK(pillarbox.destination.left == 250 && pillarbox.destination.right == 750);
    IPO_CHECK(pillarbox.destination.top == 0 && pillarbox.destination.bottom == 1000);
}

IPO_TEST(ScaleLayout_Stretch_IgnoresAspect)
{
    const VideoRects r = ComputeVideoRects(640, 480, 2560, 1080, ScaleMode::Stretch);
    IPO_CHECK(Approx(r.source.left, 0.0f) && Approx(r.source.right, 1.0f));
    IPO_CHECK(Approx(r.source.top, 0.0f) && Approx(r.source.bottom, 1.0f));
    IPO_CHECK(r.destination.left == 0 && r.destination.top == 0);
    IPO_CHECK(r.destination.right == 2560 && r.destination.bottom == 1080);
}

IPO_TEST(ScaleLayout_Center_MixedLargerWidthSmallerHeight)
{
    // 2000x500 video centered inside 1000x1000:
    // X cropped to [0.25, 0.75] filling 0..1000; Y uncropped [0, 1] placed at 250..750.
    const VideoRects r = ComputeVideoRects(2000, 500, 1000, 1000, ScaleMode::Center);
    IPO_CHECK(Approx(r.source.left, 0.25f) && Approx(r.source.right, 0.75f));
    IPO_CHECK(r.destination.left == 0 && r.destination.right == 1000);
    IPO_CHECK(Approx(r.source.top, 0.0f) && Approx(r.source.bottom, 1.0f));
    IPO_CHECK(r.destination.top == 250 && r.destination.bottom == 750);
}

IPO_TEST(ScaleLayout_ZeroDimensionsSafe)
{
    const VideoRects r = ComputeVideoRects(0, 1080, 1920, 1080, ScaleMode::Fill);
    IPO_CHECK(r.destination.left == 0 && r.destination.right == 0);
    IPO_CHECK(r.destination.top == 0 && r.destination.bottom == 0);
}

IPO_TEST(ScaleLayout_ParseScaleMode)
{
    IPO_CHECK(ParseScaleMode(L"fill") == ScaleMode::Fill);
    IPO_CHECK(ParseScaleMode(L"FIT") == ScaleMode::Fit);
    IPO_CHECK(ParseScaleMode(L"Stretch") == ScaleMode::Stretch);
    IPO_CHECK(ParseScaleMode(L"center") == ScaleMode::Center);
    IPO_CHECK(!ParseScaleMode(L"unknown").has_value());
    IPO_CHECK(!ParseScaleMode(L"").has_value());
}
