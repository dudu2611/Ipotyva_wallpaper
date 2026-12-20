// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
//
// Dedicated GPU video rendering thread: decodes a single video ONCE via DXVA (IMFMediaEngineEx)
// and transfers/presents it across N per-monitor DXGI flip-model swap chains with incremental
// hotplug support, per-monitor 240 ms ease-out fade-in, 0% CPU sleep when paused, and automatic
// DXGI device-lost recovery.
#pragma once

#include "desktop/DesktopHost.h"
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
#include <vector>

namespace ipotyva::render
{

class VideoRenderer
{
public:
    VideoRenderer() = default;
    ~VideoRenderer();

    VideoRenderer(const VideoRenderer&) = delete;
    VideoRenderer& operator=(const VideoRenderer&) = delete;

    // Starts the render thread with the initial list of monitor surfaces.
    // Optional notifyHwnd/notifyMsg receives WPARAM=media::VideoState, LPARAM=media::MfInitResult on transitions.
    [[nodiscard]] bool Start(std::vector<desktop::SurfaceInfo> surfaces, HWND notifyHwnd = nullptr,
                             UINT notifyMsg = 0) noexcept;
    void Stop() noexcept;

    void LoadVideo(std::wstring_view filePath);
    void SetScaleMode(ScaleMode mode) noexcept;
    void SetPaused(bool paused) noexcept;

    // Incrementally reconciles per-monitor swap chains against the current surface list.
    // Pass waitForCompletion=true whenever any removed surface HWND is about to be destroyed
    // on the UI thread, guaranteeing its swap chain is released first.
    void SyncSurfaces(std::vector<desktop::SurfaceInfo> surfaces, bool waitForCompletion = false) noexcept;

    [[nodiscard]] bool IsRunning() const noexcept { return running_.load(std::memory_order_acquire); }
    [[nodiscard]] media::MfInitResult MediaFoundationStatus() const noexcept
    {
        return mfStatus_.load(std::memory_order_acquire);
    }

private:
    struct MonitorTarget
    {
        std::wstring deviceName;
        HWND hwnd = nullptr;
        UINT width = 0;
        UINT height = 0;
        bool isLayered = false;
        bool isPrimary = false;
        Microsoft::WRL::ComPtr<IDXGISwapChain2> swapChain;
        Microsoft::WRL::ComPtr<ID3D11Texture2D> frameTexture;
        util::UniqueHandle latencyWaitable;
        bool hasFirstFrame = false;
        bool fadeActive = false;
        BYTE lastFadeAlpha = 0;
        std::int64_t fadeStartQpc = 0;
    };

    void ThreadMain() noexcept;
    bool InitializePipeline() noexcept;
    void ShutdownPipeline() noexcept;
    bool ReconcileTargets(const std::vector<desktop::SurfaceInfo>& desired, bool& deviceLost) noexcept;
    bool RecoverDeviceLost() noexcept;
    bool PresentAllTargets(bool& deviceLost) noexcept;
    bool PresentTarget(MonitorTarget& target, std::uint32_t videoW, std::uint32_t videoH,
                       bool blockingLatencyWait, bool& deviceLost) noexcept;
    void StartTargetFadeIn(MonitorTarget& target) noexcept;
    bool StepAllFadeIns() noexcept;
    void SleepInterruptible(std::int64_t duration100ns) noexcept;
    void WaitForNextVBlank() noexcept;
    void Wake() noexcept;
    void NotifyMediaState(media::VideoState state, media::MfInitResult mfStatus) noexcept;

    std::thread thread_;
    util::UniqueHandle wakeEvent_;
    util::UniqueHandle abortPresentEvent_;
    util::UniqueHandle surfaceSyncEvent_;
    util::UniqueHandle frameTimer_;
    HWND notifyHwnd_ = nullptr;
    UINT notifyMsg_ = 0;
    media::VideoState lastNotifiedState_ = media::VideoState::Empty;
    std::atomic<bool> running_{false};
    std::atomic<media::MfInitResult> mfStatus_{media::MfInitResult::Ok};

    // Pending commands from UI thread (lock held only briefly while copying small state).
    std::mutex cmdMutex_;
    bool stopRequested_ = false;
    bool surfacesChanged_ = false;
    std::vector<desktop::SurfaceInfo> pendingSurfaces_;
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
    std::vector<desktop::SurfaceInfo> desiredSurfaces_;
    std::vector<MonitorTarget> targets_;
    std::wstring currentVideoPath_;
    ScaleMode scaleMode_ = ScaleMode::Fill;
    bool paused_ = false;
    bool playing_ = false;
    std::int64_t qpcFrequency_ = 1;
    LONGLONG lastPts_ = -1;
    std::int64_t frameInterval100ns_ = 0;
    std::uint32_t deviceLostRetries_ = 0;
};

} // namespace ipotyva::render
