// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#include "render/VideoRenderer.h"

#include "diag/Log.h"

#include <dwmapi.h>
#include <objbase.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace ipotyva::render
{
namespace
{

constexpr double kFadeInDurationSec = 0.240;         // 240 ms ease-out per DESIGN.pt-BR.md
constexpr std::int64_t kMinFrameDelta100ns = 40'000; // 4 ms (250 fps ceiling)
constexpr std::int64_t kMaxFrameDelta100ns = 2'000'000; // 200 ms (5 fps floor)
constexpr std::int64_t kMinSleep100ns = 40'000;      // 4 ms
constexpr std::int64_t kMaxSleep100ns = 400'000;     // 40 ms
constexpr DWORD kLatencyWaitTimeoutMs = 500;
constexpr MFARGB kLetterboxColor = {0, 0, 0, 255};   // Pure black (BGRA)

constexpr std::array<DWORD, 4> kDeviceLostBackoffMs = {500, 1000, 2000, 5000};

std::int64_t NowQpc() noexcept
{
    LARGE_INTEGER li{};
    ::QueryPerformanceCounter(&li);
    return li.QuadPart;
}

bool QueryClientSize(HWND hwnd, UINT& width, UINT& height) noexcept
{
    RECT rc{};
    if (!hwnd || !::IsWindow(hwnd) || !::GetClientRect(hwnd, &rc))
    {
        return false;
    }
    const LONG w = rc.right - rc.left;
    const LONG h = rc.bottom - rc.top;
    if (w <= 0 || h <= 0)
    {
        return false;
    }
    width = static_cast<UINT>(w);
    height = static_cast<UINT>(h);
    return true;
}

} // namespace

VideoRenderer::~VideoRenderer()
{
    Stop();
}

bool VideoRenderer::Start(HWND surfaceHwnd, bool layeredSurface) noexcept
{
    if (running_.load(std::memory_order_acquire))
    {
        NotifySurfaceChanged(surfaceHwnd, layeredSurface);
        return true;
    }

    // Manual-reset wake event: cleared atomically under cmdMutex_ when draining commands.
    wakeEvent_.Reset(::CreateEventW(nullptr, TRUE, FALSE, nullptr));
    abortPresentEvent_.Reset(::CreateEventW(nullptr, TRUE, FALSE, nullptr));
    if (!wakeEvent_ || !abortPresentEvent_)
    {
        IPO_LOG_ERROR(L"CreateEventW(VideoRenderer) failed (error %lu)", ::GetLastError());
        return false;
    }

    // High-resolution waitable timer (Win10 1803+) gives accurate per-thread waits without
    // modifying global system timer resolution (timeBeginPeriod is strictly forbidden).
    frameTimer_.Reset(
        ::CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS));
    if (!frameTimer_)
    {
        frameTimer_.Reset(::CreateWaitableTimerW(nullptr, FALSE, nullptr));
    }

    {
        std::lock_guard<std::mutex> lock(cmdMutex_);
        stopRequested_ = false;
        surfaceChanged_ = true;
        pendingSurface_ = surfaceHwnd;
        pendingLayered_ = layeredSurface;
    }

    running_.store(true, std::memory_order_release);
    try
    {
        thread_ = std::thread(&VideoRenderer::ThreadMain, this);
    }
    catch (...)
    {
        running_.store(false, std::memory_order_release);
        IPO_LOG_ERROR(L"Failed to spawn render thread");
        return false;
    }
    return true;
}

void VideoRenderer::Stop() noexcept
{
    if (thread_.joinable())
    {
        {
            std::lock_guard<std::mutex> lock(cmdMutex_);
            stopRequested_ = true;
            if (abortPresentEvent_)
            {
                ::SetEvent(abortPresentEvent_.Get());
            }
        }
        Wake();
        thread_.join();
    }
    running_.store(false, std::memory_order_release);
    frameTimer_.Reset();
    abortPresentEvent_.Reset();
    wakeEvent_.Reset();
}

void VideoRenderer::LoadVideo(std::wstring_view filePath)
{
    {
        std::lock_guard<std::mutex> lock(cmdMutex_);
        pendingVideoPath_.assign(filePath);
        videoChanged_ = true;
    }
    Wake();
}

void VideoRenderer::SetScaleMode(ScaleMode mode) noexcept
{
    {
        std::lock_guard<std::mutex> lock(cmdMutex_);
        pendingScale_ = mode;
        scaleChanged_ = true;
    }
    Wake();
}

void VideoRenderer::SetPaused(bool paused) noexcept
{
    {
        std::lock_guard<std::mutex> lock(cmdMutex_);
        pendingPaused_ = paused;
        pauseChanged_ = true;
    }
    Wake();
}

void VideoRenderer::NotifyResize(UINT width, UINT height) noexcept
{
    if (width == 0 || height == 0)
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(cmdMutex_);
        pendingWidth_ = width;
        pendingHeight_ = height;
        resizePending_ = true;
    }
    Wake();
}

void VideoRenderer::NotifySurfaceChanged(HWND newSurfaceHwnd, bool layeredSurface) noexcept
{
    {
        std::lock_guard<std::mutex> lock(cmdMutex_);
        pendingSurface_ = newSurfaceHwnd;
        pendingLayered_ = layeredSurface;
        surfaceChanged_ = true;
        resizePending_ = false;
        if (!newSurfaceHwnd && abortPresentEvent_)
        {
            ::SetEvent(abortPresentEvent_.Get());
        }
    }
    Wake();
}

void VideoRenderer::Wake() noexcept
{
    if (wakeEvent_)
    {
        ::SetEvent(wakeEvent_.Get());
    }
}

bool VideoRenderer::InitializePipeline() noexcept
{
    const media::MfInitResult mfRes = mf_.Initialize();
    mfStatus_.store(mfRes, std::memory_order_release);
    if (mfRes != media::MfInitResult::Ok)
    {
        return false;
    }

    if (FAILED(d3d_.Initialize(mf_)))
    {
        return false;
    }

    if (FAILED(video_.Initialize(mf_, d3d_.DxgiManager(), wakeEvent_.Get())))
    {
        d3d_.Shutdown();
        return false;
    }

    if (surfaceHwnd_ && ::IsWindow(surfaceHwnd_))
    {
        UINT w = 0;
        UINT h = 0;
        if (QueryClientSize(surfaceHwnd_, w, h))
        {
            if (FAILED(d3d_.CreateSwapChain(surfaceHwnd_, w, h)))
            {
                return false;
            }
        }
    }

    return true;
}

void VideoRenderer::ShutdownPipeline() noexcept
{
    playing_ = false;
    hasFirstFrame_ = false;
    fadeActive_ = false;
    lastPts_ = -1;
    frameInterval100ns_ = 0;
    video_.Shutdown();
    d3d_.Shutdown();
    mf_.Shutdown();
}

bool VideoRenderer::RecoverDeviceLost() noexcept
{
    const HRESULT reason = d3d_.DeviceRemovedReason();
    IPO_LOG_WARN(L"GPU device lost (reason 0x%08lX); rebuilding D3D11 + Media Foundation pipeline",
                 static_cast<unsigned long>(reason));

    const std::size_t idx =
        (std::min)(static_cast<std::size_t>(deviceLostRetries_), kDeviceLostBackoffMs.size() - 1);
    const DWORD delayMs = kDeviceLostBackoffMs[idx];
    ++deviceLostRetries_;

    ShutdownPipeline();

    // Wait briefly for the display driver to finish resetting (interruptible on stop).
    const DWORD waitRes = ::WaitForSingleObject(wakeEvent_.Get(), delayMs);
    if (waitRes == WAIT_OBJECT_0)
    {
        std::lock_guard<std::mutex> lock(cmdMutex_);
        if (stopRequested_)
        {
            return false;
        }
    }

    if (!InitializePipeline())
    {
        IPO_LOG_ERROR(L"Pipeline recovery failed; will retry on next wake or media change");
        return false;
    }

    if (!currentVideoPath_.empty())
    {
        (void)video_.OpenFile(mf_, currentVideoPath_);
    }
    return true;
}

void VideoRenderer::StartFadeIn() noexcept
{
    if (!layeredSurface_ || !surfaceHwnd_ || !::IsWindow(surfaceHwnd_))
    {
        fadeActive_ = false;
        lastFadeAlpha_ = 255;
        return;
    }
    fadeStartQpc_ = NowQpc();
    fadeActive_ = true;
    lastFadeAlpha_ = 0;
    StepFadeIn();
}

void VideoRenderer::StepFadeIn() noexcept
{
    if (!fadeActive_ || !layeredSurface_ || !surfaceHwnd_ || !::IsWindow(surfaceHwnd_))
    {
        fadeActive_ = false;
        return;
    }

    const double elapsedSec = static_cast<double>(NowQpc() - fadeStartQpc_) / static_cast<double>(qpcFrequency_);
    const double t = std::clamp(elapsedSec / kFadeInDurationSec, 0.0, 1.0);
    // Cubic ease-out: quick initial presence, silky settle.
    const double inv = 1.0 - t;
    const double eased = 1.0 - (inv * inv * inv);
    const auto alpha = static_cast<BYTE>(std::clamp(std::lround(eased * 255.0), 1L, 255L));

    if (alpha != lastFadeAlpha_)
    {
        lastFadeAlpha_ = alpha;
        (void)::SetLayeredWindowAttributes(surfaceHwnd_, 0, alpha, LWA_ALPHA);
    }

    if (t >= 1.0)
    {
        fadeActive_ = false;
        if (lastFadeAlpha_ != 255)
        {
            lastFadeAlpha_ = 255;
            (void)::SetLayeredWindowAttributes(surfaceHwnd_, 0, 255, LWA_ALPHA);
        }
    }
}

bool VideoRenderer::PresentCurrentFrame(bool& deviceLost) noexcept
{
    deviceLost = false;
    if (!d3d_.HasSwapChain())
    {
        return false;
    }

    // 1-to-1 invariant: consume the frame latency semaphore ONLY immediately before a real Present().
    // Only Stop() or surface loss (abortPresentEvent_) interrupts this brief GPU sync wait.
    if (const HANDLE waitable = d3d_.FrameLatencyWaitable())
    {
        const HANDLE handles[2] = {abortPresentEvent_.Get(), waitable};
        const DWORD res = ::WaitForMultipleObjects(2, handles, FALSE, kLatencyWaitTimeoutMs);
        if (res != (WAIT_OBJECT_0 + 1))
        {
            return false;
        }
    }

    std::uint32_t videoW = 0;
    std::uint32_t videoH = 0;
    if (!video_.QueryNativeSize(videoW, videoH))
    {
        videoW = d3d_.Width();
        videoH = d3d_.Height();
    }

    const VideoRects rects = ComputeVideoRects(videoW, videoH, d3d_.Width(), d3d_.Height(), scaleMode_);

    Microsoft::WRL::ComPtr<ID3D11Texture2D> backBuffer;
    HRESULT hr = d3d_.AcquireBackBuffer(backBuffer);
    if (FAILED(hr))
    {
        deviceLost = D3D11Context::IsDeviceLostError(hr);
        return false;
    }

    hr = video_.TransferFrame(backBuffer.Get(), rects, kLetterboxColor);
    backBuffer.Reset();
    if (FAILED(hr))
    {
        if (D3D11Context::IsDeviceLostError(hr))
        {
            deviceLost = true;
        }
        else
        {
            IPO_LOG_WARN(L"TransferVideoFrame failed (0x%08lX)", static_cast<unsigned long>(hr));
        }
        return false;
    }

    hr = d3d_.Present();
    if (FAILED(hr))
    {
        if (D3D11Context::IsDeviceLostError(hr))
        {
            deviceLost = true;
        }
        else
        {
            IPO_LOG_WARN(L"IDXGISwapChain::Present failed (0x%08lX)", static_cast<unsigned long>(hr));
        }
        return false;
    }

    deviceLostRetries_ = 0;
    return true;
}

void VideoRenderer::SleepInterruptible(std::int64_t duration100ns) noexcept
{
    if (duration100ns <= 0)
    {
        return;
    }

    if (frameTimer_)
    {
        LARGE_INTEGER due{};
        due.QuadPart = -duration100ns; // negative = relative interval in 100-ns ticks
        if (::SetWaitableTimer(frameTimer_.Get(), &due, 0, nullptr, nullptr, FALSE))
        {
            const HANDLE handles[2] = {wakeEvent_.Get(), frameTimer_.Get()};
            const DWORD res = ::WaitForMultipleObjects(2, handles, FALSE, 100);
            if (res == WAIT_OBJECT_0)
            {
                (void)::CancelWaitableTimer(frameTimer_.Get());
            }
            return;
        }
    }

    const auto ms = static_cast<DWORD>((std::max)(1LL, duration100ns / 10'000));
    (void)::WaitForSingleObject(wakeEvent_.Get(), ms);
}

void VideoRenderer::WaitForNextVBlank() noexcept
{
    const std::int64_t before = NowQpc();
    const HRESULT hr = ::DwmFlush();
    const std::int64_t elapsedTicks = NowQpc() - before;
    const double elapsedMs = (static_cast<double>(elapsedTicks) * 1000.0) / static_cast<double>(qpcFrequency_);

    // Guard against RDP / locked desktop / headless sessions where DwmFlush returns immediately.
    if (FAILED(hr) || elapsedMs < 1.0)
    {
        (void)::WaitForSingleObject(wakeEvent_.Get(), 16);
    }
}

void VideoRenderer::ThreadMain() noexcept
{
    LARGE_INTEGER freq{};
    ::QueryPerformanceFrequency(&freq);
    qpcFrequency_ = freq.QuadPart > 0 ? freq.QuadPart : 1;

    // MTA on render thread: matches Media Foundation's free-threaded worker callbacks.
    const HRESULT comHr = ::CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool comInitialized = SUCCEEDED(comHr);

    bool pipelineReady = false;

    for (;;)
    {
        // 1) Drain pending commands from UI thread.
        bool doStop = false;
        bool doSurface = false;
        HWND newSurface = nullptr;
        bool newLayered = false;
        bool doResize = false;
        UINT newW = 0;
        UINT newH = 0;
        bool doVideo = false;
        std::wstring newVideoPath;
        bool doScale = false;
        ScaleMode newScale = ScaleMode::Fill;
        bool doPause = false;
        bool newPaused = false;

        {
            std::lock_guard<std::mutex> lock(cmdMutex_);
            // Reset manual-reset wake event while holding cmdMutex_ so no UI command can be lost.
            ::ResetEvent(wakeEvent_.Get());
            doStop = stopRequested_;
            if (surfaceChanged_)
            {
                doSurface = true;
                newSurface = pendingSurface_;
                newLayered = pendingLayered_;
                surfaceChanged_ = false;
                if (newSurface && !doStop)
                {
                    ::ResetEvent(abortPresentEvent_.Get());
                }
            }
            if (resizePending_)
            {
                doResize = true;
                newW = pendingWidth_;
                newH = pendingHeight_;
                resizePending_ = false;
            }
            if (videoChanged_)
            {
                doVideo = true;
                newVideoPath = pendingVideoPath_;
                videoChanged_ = false;
            }
            if (scaleChanged_)
            {
                doScale = true;
                newScale = pendingScale_;
                scaleChanged_ = false;
            }
            if (pauseChanged_)
            {
                doPause = true;
                newPaused = pendingPaused_;
                pauseChanged_ = false;
            }
        }

        if (doStop)
        {
            break;
        }

        // 2) Apply surface change (initial attach, Explorer crash detach, or Explorer recovery).
        if (doSurface)
        {
            surfaceHwnd_ = newSurface;
            layeredSurface_ = newLayered;
            hasFirstFrame_ = false;
            fadeActive_ = false;
            lastFadeAlpha_ = 0;

            if (!surfaceHwnd_ || !::IsWindow(surfaceHwnd_))
            {
                if (playing_)
                {
                    video_.Pause();
                    playing_ = false;
                }
                d3d_.DestroySwapChain();
            }
            else if (pipelineReady)
            {
                UINT w = 0;
                UINT h = 0;
                if (QueryClientSize(surfaceHwnd_, w, h))
                {
                    const HRESULT hr = d3d_.CreateSwapChain(surfaceHwnd_, w, h);
                    if (D3D11Context::IsDeviceLostError(hr))
                    {
                        pipelineReady = RecoverDeviceLost();
                    }
                }
            }
        }

        // 3) Lazy-initialize D3D11 + Media Foundation once we have a video to play.
        if (doVideo)
        {
            currentVideoPath_ = newVideoPath;
            hasFirstFrame_ = false;
            fadeActive_ = false;
            lastPts_ = -1;
            frameInterval100ns_ = 0;

            if (currentVideoPath_.empty())
            {
                playing_ = false;
                video_.Close();
            }
            else
            {
                if (!pipelineReady)
                {
                    pipelineReady = InitializePipeline();
                }
                if (pipelineReady)
                {
                    playing_ = false;
                    (void)video_.OpenFile(mf_, currentVideoPath_);
                }
            }
        }

        // 4) Apply resize.
        if (doResize && pipelineReady && d3d_.HasSwapChain())
        {
            const HRESULT hr = d3d_.ResizeSwapChain(newW, newH);
            if (D3D11Context::IsDeviceLostError(hr))
            {
                pipelineReady = RecoverDeviceLost();
            }
            else if (SUCCEEDED(hr) && paused_ && video_.State() == media::VideoState::Ready)
            {
                bool lost = false;
                (void)PresentCurrentFrame(lost);
                if (lost)
                {
                    pipelineReady = RecoverDeviceLost();
                }
            }
        }

        // 5) Apply scale mode change.
        if (doScale)
        {
            scaleMode_ = newScale;
            if (pipelineReady && paused_ && d3d_.HasSwapChain() &&
                video_.State() == media::VideoState::Ready)
            {
                bool lost = false;
                (void)PresentCurrentFrame(lost);
                if (lost)
                {
                    pipelineReady = RecoverDeviceLost();
                }
            }
        }

        // 6) Apply pause state.
        if (doPause)
        {
            paused_ = newPaused;
        }

        // 7) Reconcile playback state with Media Engine readiness.
        const bool canPlay = pipelineReady && d3d_.HasSwapChain() && !paused_ && !currentVideoPath_.empty() &&
                             video_.State() == media::VideoState::Ready;
        if (canPlay && !playing_)
        {
            video_.Play();
            playing_ = true;
        }
        else if (!canPlay && playing_)
        {
            video_.Pause();
            playing_ = false;
        }

        // 8) Idle / Paused / Loading: sleep indefinitely in kernel => 0.00% CPU, 0 wakeups/sec.
        if (!canPlay)
        {
            (void)::WaitForSingleObject(wakeEvent_.Get(), INFINITE);
            continue;
        }

        // 9) Active playback: query Media Engine clock for a newly decoded GPU frame.
        LONGLONG pts = 0;
        const HRESULT tickHr = video_.OnVideoStreamTick(pts);
        if (tickHr == S_OK)
        {
            if (lastPts_ >= 0 && pts > lastPts_)
            {
                const std::int64_t delta = pts - lastPts_;
                if (delta >= kMinFrameDelta100ns && delta <= kMaxFrameDelta100ns)
                {
                    // Exponential moving average smooths minor timestamp jitter.
                    frameInterval100ns_ = (frameInterval100ns_ == 0)
                                              ? delta
                                              : ((frameInterval100ns_ * 3 + delta) / 4);
                }
            }
            lastPts_ = pts;

            bool deviceLost = false;
            if (PresentCurrentFrame(deviceLost))
            {
                if (!hasFirstFrame_)
                {
                    hasFirstFrame_ = true;
                    StartFadeIn();
                }
                else if (fadeActive_)
                {
                    StepFadeIn();
                }

                // Once fade-in finishes, sleep ~80% of the video frame interval so a 30 fps video
                // on a 144/240 Hz display wakes ~30 times/sec instead of 144/240 times/sec.
                if (!fadeActive_ && frameInterval100ns_ >= 100'000)
                {
                    const std::int64_t sleepTime =
                        std::clamp((frameInterval100ns_ * 4) / 5, kMinSleep100ns, kMaxSleep100ns);
                    SleepInterruptible(sleepTime);
                }
            }
            else if (deviceLost)
            {
                pipelineReady = RecoverDeviceLost();
            }
            else
            {
                // Transient skip: never busy-spin back into OnVideoStreamTick.
                WaitForNextVBlank();
            }
        }
        else
        {
            if (fadeActive_)
            {
                StepFadeIn();
            }
            WaitForNextVBlank();
        }
    }

    ShutdownPipeline();
    if (comInitialized)
    {
        ::CoUninitialize();
    }
    running_.store(false, std::memory_order_release);
}

} // namespace ipotyva::render
