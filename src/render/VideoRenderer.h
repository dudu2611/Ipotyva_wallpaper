// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
//
// Dedicated GPU video rendering thread: bridges Media Foundation (DXVA frame-server) and
// Direct3D 11 / DXGI flip-model presentation with adaptive frame pacing, 240 ms ease-out
// fade-in, 0% CPU sleep when paused, and automatic DXGI device-lost recovery.
#pragma once

#include "media/MfRuntime.h"
#include "media/VideoSource.h"
#include "render/D3D11Context.h"
#include "render/ScaleLayout.h"
#include "util/UniqueHandle.h"

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

namespace ipotyva::render
{

class VideoRenderer
{
public:
    VideoRenderer() = default;
    ~VideoRenderer();

    VideoRenderer(const VideoRenderer&) = delete;
    VideoRenderer& operator=(const VideoRenderer&) = delete;

    // Starts the render thread. Non-blocking; D3D11/Media Foundation initialize on the render thread.
    [[nodiscard]] bool Start(HWND surfaceHwnd, bool layeredSurface) noexcept;
    void Stop() noexcept;

    void LoadVideo(std::wstring_view filePath);
    void SetScaleMode(ScaleMode mode) noexcept;
    void SetPaused(bool paused) noexcept;
    void NotifyResize(UINT width, UINT height) noexcept;
    void NotifySurfaceChanged(HWND newSurfaceHwnd, bool layeredSurface) noexcept;

    [[nodiscard]] bool IsRunning() const noexcept { return running_.load(std::memory_order_acquire); }
    [[nodiscard]] media::MfInitResult MediaFoundationStatus() const noexcept
    {
        return mfStatus_.load(std::memory_order_acquire);
    }

private:
    void ThreadMain() noexcept;
    bool InitializePipeline() noexcept;
    void ShutdownPipeline() noexcept;
    bool RecoverDeviceLost() noexcept;
    bool PresentCurrentFrame(bool& deviceLost) noexcept;
    void StartFadeIn() noexcept;
    void StepFadeIn() noexcept;
    void SleepInterruptible(std::int64_t duration100ns) noexcept;
    void WaitForNextVBlank() noexcept;
    void Wake() noexcept;

    std::thread thread_;
    util::UniqueHandle wakeEvent_;
    util::UniqueHandle abortPresentEvent_;
    util::UniqueHandle frameTimer_;
    std::atomic<bool> running_{false};
    std::atomic<media::MfInitResult> mfStatus_{media::MfInitResult::Ok};

    // Pending commands from UI thread (lock held only for copying small command state).
    std::mutex cmdMutex_;
    bool stopRequested_ = false;
    bool surfaceChanged_ = false;
    HWND pendingSurface_ = nullptr;
    bool pendingLayered_ = false;
    bool resizePending_ = false;
    UINT pendingWidth_ = 0;
    UINT pendingHeight_ = 0;
    bool videoChanged_ = false;
    std::wstring pendingVideoPath_;
    bool scaleChanged_ = false;
    ScaleMode pendingScale_ = ScaleMode::Fill;
    bool pauseChanged_ = false;
    bool pendingPaused_ = false;

    // Render-thread-only state (never accessed from the UI thread).
    media::MfRuntime mf_;
    D3D11Context d3d_;
    media::VideoSource video_;
    HWND surfaceHwnd_ = nullptr;
    bool layeredSurface_ = false;
    std::wstring currentVideoPath_;
    ScaleMode scaleMode_ = ScaleMode::Fill;
    bool paused_ = false;
    bool playing_ = false;
    bool hasFirstFrame_ = false;
    bool fadeActive_ = false;
    BYTE lastFadeAlpha_ = 0;
    std::int64_t fadeStartQpc_ = 0;
    std::int64_t qpcFrequency_ = 1;
    LONGLONG lastPts_ = -1;
    std::int64_t frameInterval100ns_ = 0;
    std::uint32_t deviceLostRetries_ = 0;
};

} // namespace ipotyva::render
