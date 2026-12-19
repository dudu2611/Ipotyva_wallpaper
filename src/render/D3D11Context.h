// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
//
// Owns the Direct3D 11 device, IMFDXGIDeviceManager (for DXVA hardware decode sharing),
// and DXGI flip-model swap chain (DXGI_SWAP_EFFECT_FLIP_DISCARD + waitable frame latency).
#pragma once

#include "media/MfRuntime.h"
#include "util/UniqueHandle.h"

#include <windows.h>
#include <d3d11.h>
#include <dxgi1_3.h>
#include <mfobjects.h>
#include <wrl/client.h>

namespace ipotyva::render
{

class D3D11Context
{
public:
    D3D11Context() = default;
    ~D3D11Context();

    D3D11Context(const D3D11Context&) = delete;
    D3D11Context& operator=(const D3D11Context&) = delete;

    [[nodiscard]] HRESULT Initialize(const media::MfRuntime& mf) noexcept;
    void Shutdown() noexcept;

    [[nodiscard]] HRESULT CreateSwapChain(HWND hwnd, UINT width, UINT height) noexcept;
    void DestroySwapChain() noexcept;
    [[nodiscard]] HRESULT ResizeSwapChain(UINT width, UINT height) noexcept;

    [[nodiscard]] HRESULT AcquireBackBuffer(Microsoft::WRL::ComPtr<ID3D11Texture2D>& out) const noexcept;
    [[nodiscard]] HRESULT Present() noexcept;

    [[nodiscard]] ID3D11Device* Device() const noexcept { return device_.Get(); }
    [[nodiscard]] IMFDXGIDeviceManager* DxgiManager() const noexcept { return dxgiManager_.Get(); }
    [[nodiscard]] HANDLE FrameLatencyWaitable() const noexcept { return frameLatencyWaitable_.Get(); }
    [[nodiscard]] UINT Width() const noexcept { return width_; }
    [[nodiscard]] UINT Height() const noexcept { return height_; }
    [[nodiscard]] bool HasSwapChain() const noexcept { return swapChain_ != nullptr; }
    [[nodiscard]] HRESULT DeviceRemovedReason() const noexcept;

    [[nodiscard]] static bool IsDeviceLostError(HRESULT hr) noexcept;

private:
    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
    Microsoft::WRL::ComPtr<IDXGIFactory2> factory_;
    Microsoft::WRL::ComPtr<IMFDXGIDeviceManager> dxgiManager_;
    Microsoft::WRL::ComPtr<IDXGISwapChain2> swapChain_;
    util::UniqueHandle frameLatencyWaitable_;
    UINT resetToken_ = 0;
    UINT width_ = 0;
    UINT height_ = 0;
};

} // namespace ipotyva::render
