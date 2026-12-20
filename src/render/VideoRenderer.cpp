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

constexpr double kFadeInDurationSec = 0.240;           // 240 ms ease-out per DESIGN.pt-BR.md
constexpr std::int64_t kMinFrameDelta100ns = 40'000;   // 4 ms (250 fps ceiling)
constexpr std::int64_t kMaxFrameDelta100ns = 2'000'000; // 200 ms (5 fps floor)
constexpr std::int64_t kMinSleep100ns = 40'000;        // 4 ms
constexpr std::int64_t kMaxSleep100ns = 400'000;       // 40 ms
constexpr DWORD kPrimaryLatencyTimeoutMs = 500;
constexpr DWORD kSurfaceSyncTimeoutMs = 2000;
constexpr MFARGB kLetterboxColor = {0, 0, 0, 255};     // Pure black (BGRA)

constexpr std::array<DWORD, 4> kDeviceLostBackoffMs = {500, 1000, 2000, 5000};

std::int64_t NowQpc() noexcept
{
    LARGE_INTEGER li{};
    ::QueryPerformanceCounter(&li);
    return li.QuadPart;
}

} // namespace

VideoRenderer::~VideoRenderer()
{
    Stop();
}

bool VideoRenderer::Start(std::vector<desktop::SurfaceInfo> surfaces, HWND notifyHwnd,
                          UINT notifyMsg) noexcept
{
    if (running_.load(std::memory_order_acquire))
    {
        SyncSurfaces(std::move(surfaces), /*waitForCompletion=*/false);
        return true;
    }

    notifyHwnd_ = notifyHwnd;
    notifyMsg_ = notifyMsg;
    lastNotifiedState_ = media::VideoState::Empty;

    wakeEvent_.Reset(::CreateEventW(nullptr, TRUE, FALSE, nullptr));
    abortPresentEvent_.Reset(::CreateEventW(nullptr, TRUE, FALSE, nullptr));
    surfaceSyncEvent_.Reset(::CreateEventW(nullptr, TRUE, TRUE, nullptr));
    if (!wakeEvent_ || !abortPresentEvent_ || !surfaceSyncEvent_)
    {
        IPO_LOG_ERROR(L"CreateEventW(VideoRenderer) failed (error %lu)", ::GetLastError());
        return false;
    }

    // High-resolution waitable timer (Win10 1803+) gives accurate per-thread waits without
    // touching global system timer resolution (timeBeginPeriod is strictly forbidden).
    frameTimer_.Reset(
        ::CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS));
    if (!frameTimer_)
    {
        frameTimer_.Reset(::CreateWaitableTimerW(nullptr, FALSE, nullptr));
    }

    {
        std::lock_guard<std::mutex> lock(cmdMutex_);
        stopRequested_ = false;
        surfacesChanged_ = true;
        pendingSurfaces_ = std::move(surfaces);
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
    surfaceSyncEvent_.Reset();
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

void VideoRenderer::SyncSurfaces(std::vector<desktop::SurfaceInfo> surfaces,
                                 bool waitForCompletion) noexcept
{
    if (!running_.load(std::memory_order_acquire))
    {
        return;
    }

    const bool clearingAll = surfaces.empty();
    {
        std::lock_guard<std::mutex> lock(cmdMutex_);
        pendingSurfaces_ = std::move(surfaces);
        surfacesChanged_ = true;
        if (surfaceSyncEvent_)
        {
            ::ResetEvent(surfaceSyncEvent_.Get());
        }
        if ((clearingAll || waitForCompletion) && abortPresentEvent_)
        {
            ::SetEvent(abortPresentEvent_.Get());
        }
    }
    Wake();

    if (waitForCompletion && surfaceSyncEvent_)
    {
        const DWORD waitRes = ::WaitForSingleObject(surfaceSyncEvent_.Get(), kSurfaceSyncTimeoutMs);
        if (waitRes != WAIT_OBJECT_0)
        {
            IPO_LOG_WARN(L"Timed out waiting for render thread surface sync (res=%lu)", waitRes);
        }
    }
}

void VideoRenderer::Wake() noexcept
{
    if (wakeEvent_)
    {
        ::SetEvent(wakeEvent_.Get());
    }
}

void VideoRenderer::NotifyMediaState(media::VideoState state, media::MfInitResult mfStatus) noexcept
{
    if (state == lastNotifiedState_ && mfStatus == media::MfInitResult::Ok)
    {
        return;
    }
    lastNotifiedState_ = state;
    if (notifyHwnd_ && notifyMsg_ != 0 && ::IsWindow(notifyHwnd_))
    {
        ::PostMessageW(notifyHwnd_, notifyMsg_, static_cast<WPARAM>(state), static_cast<LPARAM>(mfStatus));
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

    bool deviceLost = false;
    if (!desiredSurfaces_.empty())
    {
        (void)ReconcileTargets(desiredSurfaces_, deviceLost);
    }

    return true;
}

void VideoRenderer::ShutdownPipeline() noexcept
{
    playing_ = false;
    lastPts_ = -1;
    frameInterval100ns_ = 0;
    targets_.clear();
    video_.Shutdown();
    d3d_.Shutdown();
    mf_.Shutdown();
}

bool VideoRenderer::ReconcileTargets(const std::vector<desktop::SurfaceInfo>& desired,
                                     bool& deviceLost) noexcept
{
    deviceLost = false;

    if (desired.empty())
    {
        if (playing_)
        {
            video_.Pause();
            playing_ = false;
        }
        targets_.clear();
        return true;
    }

    std::vector<MonitorTarget> pool = std::move(targets_);
    targets_.clear();

    bool allOk = true;
    for (const auto& info : desired)
    {
        if (!info.hwnd || !::IsWindow(info.hwnd) || info.width == 0 || info.height == 0)
        {
            continue;
        }

        // Reuse existing swap chain when the same monitor HWND stayed alive (zero flicker).
        MonitorTarget* existing = nullptr;
        for (auto& candidate : pool)
        {
            if (candidate.swapChain && candidate.hwnd == info.hwnd && candidate.deviceName == info.deviceName)
            {
                existing = &candidate;
                break;
            }
        }

        if (existing)
        {
            MonitorTarget reused = std::move(*existing);
            reused.isLayered = info.isLayered;
            reused.isPrimary = info.isPrimary;
            if (reused.width != info.width || reused.height != info.height || !reused.frameTexture)
            {
                const HRESULT hr = d3d_.ResizeSwapChain(reused.swapChain.Get(), info.width, info.height);
                if (SUCCEEDED(hr))
                {
                    const HRESULT texHr =
                        d3d_.CreateRenderTexture(info.width, info.height, reused.frameTexture);
                    if (SUCCEEDED(texHr))
                    {
                        reused.width = info.width;
                        reused.height = info.height;
                    }
                    else
                    {
                        if (D3D11Context::IsDeviceLostError(texHr))
                        {
                            deviceLost = true;
                            return false;
                        }
                        allOk = false;
                    }
                }
                else
                {
                    if (D3D11Context::IsDeviceLostError(hr))
                    {
                        deviceLost = true;
                        return false;
                    }
                    allOk = false;
                }
            }
            try
            {
                targets_.push_back(std::move(reused));
            }
            catch (...)
            {
                allOk = false;
            }
        }
        else
        {
            MonitorTarget created{};
            created.deviceName = info.deviceName;
            created.hwnd = info.hwnd;
            created.width = info.width;
            created.height = info.height;
            created.isLayered = info.isLayered;
            created.isPrimary = info.isPrimary;

            HRESULT hr = d3d_.CreateSwapChain(info.hwnd, info.width, info.height, created.swapChain,
                                              created.latencyWaitable);
            if (SUCCEEDED(hr))
            {
                hr = d3d_.CreateRenderTexture(info.width, info.height, created.frameTexture);
            }
            if (SUCCEEDED(hr))
            {
                try
                {
                    targets_.push_back(std::move(created));
                }
                catch (...)
                {
                    allOk = false;
                }
            }
            else
            {
                if (D3D11Context::IsDeviceLostError(hr))
                {
                    deviceLost = true;
                    return false;
                }
                allOk = false;
            }
        }
    }

    // Any remaining MonitorTargets in `pool` are destroyed right here, releasing their swap chains.
    return allOk;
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

void VideoRenderer::StartTargetFadeIn(MonitorTarget& target) noexcept
{
    if (!target.isLayered || !target.hwnd || !::IsWindow(target.hwnd))
    {
        target.fadeActive = false;
        target.lastFadeAlpha = 255;
        return;
    }
    target.fadeStartQpc = NowQpc();
    target.fadeActive = true;
    target.lastFadeAlpha = 0;
    (void)StepAllFadeIns();
}

bool VideoRenderer::StepAllFadeIns() noexcept
{
    bool anyActive = false;
    const std::int64_t now = NowQpc();

    for (auto& target : targets_)
    {
        if (!target.fadeActive)
        {
            continue;
        }
        if (!target.isLayered || !target.hwnd || !::IsWindow(target.hwnd))
        {
            target.fadeActive = false;
            continue;
        }

        const double elapsedSec =
            static_cast<double>(now - target.fadeStartQpc) / static_cast<double>(qpcFrequency_);
        const double t = std::clamp(elapsedSec / kFadeInDurationSec, 0.0, 1.0);
        const double inv = 1.0 - t;
        const double eased = 1.0 - (inv * inv * inv);
        const auto alpha = static_cast<BYTE>(std::clamp(std::lround(eased * 255.0), 1L, 255L));

        if (alpha != target.lastFadeAlpha)
        {
            target.lastFadeAlpha = alpha;
            (void)::SetLayeredWindowAttributes(target.hwnd, 0, alpha, LWA_ALPHA);
        }

        if (t >= 1.0)
        {
            target.fadeActive = false;
            if (target.lastFadeAlpha != 255)
            {
                target.lastFadeAlpha = 255;
                (void)::SetLayeredWindowAttributes(target.hwnd, 0, 255, LWA_ALPHA);
            }
        }
        else
        {
            anyActive = true;
        }
    }

    return anyActive;
}

bool VideoRenderer::PresentTarget(MonitorTarget& target, std::uint32_t videoW, std::uint32_t videoH,
                                  bool blockingLatencyWait, bool& deviceLost) noexcept
{
    deviceLost = false;
    if (!target.swapChain || !target.frameTexture || !target.hwnd || !::IsWindow(target.hwnd))
    {
        return false;
    }

    const std::uint32_t srcW = (videoW > 0) ? videoW : target.width;
    const std::uint32_t srcH = (videoH > 0) ? videoH : target.height;
    const VideoRects rects = ComputeVideoRects(srcW, srcH, target.width, target.height, scaleMode_);

    // Render into our stable offscreen texture FIRST (decoupled from rotating FLIP_DISCARD back
    // buffers and before consuming latencyWaitable, preserving the 1-to-1 wait/Present invariant).
    HRESULT hr = video_.TransferFrame(target.frameTexture.Get(), rects, kLetterboxColor);
    if (hr != S_OK)
    {
        if (D3D11Context::IsDeviceLostError(hr))
        {
            deviceLost = true;
        }
        else if (FAILED(hr))
        {
            IPO_LOG_WARN(L"TransferVideoFrame(%s) failed (0x%08lX)", target.deviceName.c_str(),
                         static_cast<unsigned long>(hr));
        }
        return false;
    }

    // 1-to-1 invariant: consume this swap chain's latency waitable ONLY right before Present().
    // Primary monitor blocks up to kPrimaryLatencyTimeoutMs; secondary monitors use a non-blocking
    // check so a slower refresh-rate display (e.g. 60 Hz beside 144 Hz) never stalls the faster one.
    if (const HANDLE waitable = target.latencyWaitable.Get())
    {
        const HANDLE handles[2] = {abortPresentEvent_.Get(), waitable};
        const DWORD timeout = blockingLatencyWait ? kPrimaryLatencyTimeoutMs : 0;
        const DWORD res = ::WaitForMultipleObjects(2, handles, FALSE, timeout);
        if (res != (WAIT_OBJECT_0 + 1))
        {
            return false;
        }
    }

    Microsoft::WRL::ComPtr<ID3D11Texture2D> backBuffer;
    hr = target.swapChain->GetBuffer(0, IID_PPV_ARGS(&backBuffer));
    if (FAILED(hr))
    {
        deviceLost = D3D11Context::IsDeviceLostError(hr);
        return false;
    }

    d3d_.CopyTexture(backBuffer.Get(), target.frameTexture.Get());
    backBuffer.Reset();

    hr = target.swapChain->Present(1, 0);
    if (FAILED(hr))
    {
        if (D3D11Context::IsDeviceLostError(hr))
        {
            deviceLost = true;
        }
        else
        {
            IPO_LOG_WARN(L"IDXGISwapChain::Present(%s) failed (0x%08lX)", target.deviceName.c_str(),
                         static_cast<unsigned long>(hr));
        }
        return false;
    }

    if (!target.hasFirstFrame)
    {
        target.hasFirstFrame = true;
        StartTargetFadeIn(target);
    }

    return true;
}

bool VideoRenderer::PresentAllTargets(bool& deviceLost) noexcept
{
    deviceLost = false;
    if (targets_.empty())
    {
        return false;
    }

    std::uint32_t videoW = 0;
    std::uint32_t videoH = 0;
    (void)video_.QueryNativeSize(videoW, videoH);

    bool anyPresented = false;
    for (std::size_t i = 0; i < targets_.size(); ++i)
    {
        bool targetLost = false;
        const bool blockingWait = (i == 0);
        if (PresentTarget(targets_[i], videoW, videoH, blockingWait, targetLost))
        {
            anyPresented = true;
        }
        else if (targetLost)
        {
            deviceLost = true;
            return false;
        }
    }

    if (anyPresented)
    {
        deviceLostRetries_ = 0;
    }
    return anyPresented;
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
        due.QuadPart = -duration100ns;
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

    const HRESULT comHr = ::CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool comInitialized = SUCCEEDED(comHr);

    bool pipelineReady = false;

    for (;;)
    {
        // 1) Drain pending commands from UI thread.
        bool doStop = false;
        bool doSurfaces = false;
        std::vector<desktop::SurfaceInfo> newSurfaces;
        bool doVideo = false;
        std::wstring newVideoPath;
        bool doScale = false;
        ScaleMode newScale = ScaleMode::Fill;
        bool doPause = false;
        bool newPaused = false;

        {
            std::lock_guard<std::mutex> lock(cmdMutex_);
            ::ResetEvent(wakeEvent_.Get());
            doStop = stopRequested_;
            if (surfacesChanged_)
            {
                doSurfaces = true;
                newSurfaces = pendingSurfaces_;
                surfacesChanged_ = false;
                if (!newSurfaces.empty() && !doStop)
                {
                    ::ResetEvent(abortPresentEvent_.Get());
                }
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
            if (surfaceSyncEvent_)
            {
                ::SetEvent(surfaceSyncEvent_.Get());
            }
            break;
        }

        // 2) Apply surface list changes (hotplug, resize, DPI change, Explorer restart).
        if (doSurfaces)
        {
            desiredSurfaces_ = std::move(newSurfaces);
            if (pipelineReady)
            {
                bool deviceLost = false;
                (void)ReconcileTargets(desiredSurfaces_, deviceLost);
                if (deviceLost)
                {
                    pipelineReady = RecoverDeviceLost();
                }
                else if (paused_ && !targets_.empty() && video_.State() == media::VideoState::Ready)
                {
                    bool lost = false;
                    (void)PresentAllTargets(lost);
                    if (lost)
                    {
                        pipelineReady = RecoverDeviceLost();
                    }
                }
            }
            // Notify UI thread that all removed swap chains have been safely destroyed.
            if (surfaceSyncEvent_)
            {
                ::SetEvent(surfaceSyncEvent_.Get());
            }
        }

        // 3) Lazy-initialize D3D11 + Media Foundation once we have a video to play.
        if (doVideo)
        {
            currentVideoPath_ = newVideoPath;
            lastPts_ = -1;
            frameInterval100ns_ = 0;

            if (currentVideoPath_.empty())
            {
                // Fully tear down D3D11 + DXVA + Media Engine when the video is removed so VRAM
                // and hardware video decoder sessions are released cleanly to the OS.
                ShutdownPipeline();
                pipelineReady = false;
                NotifyMediaState(media::VideoState::Empty, mfStatus_.load(std::memory_order_acquire));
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
                    const HRESULT openHr = video_.OpenFile(mf_, currentVideoPath_);
                    if (FAILED(openHr))
                    {
                        NotifyMediaState(media::VideoState::Error, media::MfInitResult::Ok);
                    }
                }
                else
                {
                    NotifyMediaState(media::VideoState::Error, mfStatus_.load(std::memory_order_acquire));
                }
            }
        }

        // 4) Apply scale mode change.
        if (doScale)
        {
            scaleMode_ = newScale;
            if (pipelineReady && paused_ && !targets_.empty() &&
                video_.State() == media::VideoState::Ready)
            {
                bool lost = false;
                (void)PresentAllTargets(lost);
                if (lost)
                {
                    pipelineReady = RecoverDeviceLost();
                }
            }
        }

        // 5) Apply pause state.
        if (doPause)
        {
            paused_ = newPaused;
        }

        // 6) Reconcile playback state with Media Engine readiness.
        const media::VideoState vState = video_.State();
        if (vState == media::VideoState::Ready || vState == media::VideoState::Error)
        {
            NotifyMediaState(vState, mfStatus_.load(std::memory_order_acquire));
        }

        const bool canPlay = pipelineReady && !targets_.empty() && !paused_ && !currentVideoPath_.empty() &&
                             vState == media::VideoState::Ready;
        if (canPlay && !playing_)
        {
            video_.Play();
            playing_ = true;
        }
        else if (!canPlay && playing_)
        {
            video_.Pause();
            playing_ = false;
            d3d_.Trim();
        }

        // 7) Idle / Paused / Loading / Zero monitors: block in kernel => 0.00% CPU.
        if (!canPlay)
        {
            (void)::WaitForSingleObject(wakeEvent_.Get(), INFINITE);
            continue;
        }

        // 8) Active playback: query Media Engine clock for a newly decoded GPU frame.
        LONGLONG pts = 0;
        const HRESULT tickHr = video_.OnVideoStreamTick(pts);
        if (tickHr == S_OK)
        {
            if (lastPts_ >= 0 && pts > lastPts_)
            {
                const std::int64_t delta = pts - lastPts_;
                if (delta >= kMinFrameDelta100ns && delta <= kMaxFrameDelta100ns)
                {
                    frameInterval100ns_ = (frameInterval100ns_ == 0)
                                              ? delta
                                              : ((frameInterval100ns_ * 3 + delta) / 4);
                }
            }
            lastPts_ = pts;

            bool deviceLost = false;
            if (PresentAllTargets(deviceLost))
            {
                const bool anyFadeActive = StepAllFadeIns();
                if (!anyFadeActive && frameInterval100ns_ >= 100'000)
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
                WaitForNextVBlank();
            }
        }
        else
        {
            (void)StepAllFadeIns();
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
