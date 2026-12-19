// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
//
// GPU-accelerated video decoder built on Media Foundation's IMFMediaEngineEx in frame-server mode.
// Decodes directly to DXVA GPU textures; TransferVideoFrame blits straight to a D3D11 backbuffer
// with zero CPU frame copies.
#pragma once

#include "media/MfRuntime.h"
#include "render/ScaleLayout.h"

#include <windows.h>
#include <d3d11.h>
#include <mfmediaengine.h>
#include <wrl/client.h>

#include <atomic>
#include <cstdint>
#include <string_view>

namespace ipotyva::media
{

enum class VideoState
{
    Empty,
    Loading,
    Ready,
    Error,
};

class VideoSource
{
public:
    VideoSource() noexcept;
    ~VideoSource();

    VideoSource(const VideoSource&) = delete;
    VideoSource& operator=(const VideoSource&) = delete;

    // Creates the underlying IMFMediaEngineEx bound to dxgiManager.
    // stateWakeEvent (optional, non-owning) is signaled whenever media state changes (CanPlay, Error, etc.).
    [[nodiscard]] HRESULT Initialize(const MfRuntime& mf, IMFDXGIDeviceManager* dxgiManager,
                                     HANDLE stateWakeEvent) noexcept;
    void Shutdown() noexcept;

    // Opens a local video file via IMFByteStream (handles arbitrary Unicode paths, spaces, '#', '%',
    // and never allows unintended remote URL loads).
    [[nodiscard]] HRESULT OpenFile(const MfRuntime& mf, std::wstring_view filePath) noexcept;
    void Close() noexcept;

    void Play() noexcept;
    void Pause() noexcept;

    // Checks whether a new video frame is ready at the current presentation clock.
    // Returns S_OK when a fresh frame should be transferred, S_FALSE otherwise.
    [[nodiscard]] HRESULT OnVideoStreamTick(LONGLONG& pts) noexcept;

    // Blits the decoded GPU frame into targetTexture using DXVA VideoProcessorBlt.
    [[nodiscard]] HRESULT TransferFrame(ID3D11Texture2D* targetTexture, const render::VideoRects& rects,
                                        MFARGB borderColor) noexcept;

    [[nodiscard]] bool QueryNativeSize(std::uint32_t& width, std::uint32_t& height) const noexcept;
    [[nodiscard]] VideoState State() const noexcept { return state_.load(std::memory_order_acquire); }
    [[nodiscard]] HRESULT LastErrorHr() const noexcept { return lastErrorHr_.load(std::memory_order_acquire); }

private:
    class NotifyCallback;
    void OnEngineEvent(DWORD eventId, DWORD_PTR param1, DWORD param2) noexcept;

    Microsoft::WRL::ComPtr<IMFMediaEngineEx> engine_;
    Microsoft::WRL::ComPtr<NotifyCallback> callback_;
    HANDLE wakeEvent_ = nullptr;
    std::atomic<VideoState> state_{VideoState::Empty};
    std::atomic<HRESULT> lastErrorHr_{S_OK};
};

} // namespace ipotyva::media
