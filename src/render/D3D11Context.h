// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
//
// Owns the shared Direct3D 11 video device, IMFDXGIDeviceManager (DXVA hardware decode sharing),
// and DXGI factory used to create one flip-model swap chain per active physical monitor.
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

    [[nodiscard]] HRESULT CreateSwapChain(HWND hwnd, UINT width, UINT height,
                                          Microsoft::WRL::ComPtr<IDXGISwapChain2>& outSwapChain,
                                          util::UniqueHandle& outLatencyWaitable) const noexcept;

    [[nodiscard]] HRESULT ResizeSwapChain(IDXGISwapChain2* swapChain, UINT width, UINT height) const noexcept;

    // Creates an offscreen BGRA8 render-target texture used as the stable TransferVideoFrame
    // target, decoupled from DXGI FLIP_DISCARD back-buffer rotation.
    [[nodiscard]] HRESULT CreateRenderTexture(UINT width, UINT height,
                                              Microsoft::WRL::ComPtr<ID3D11Texture2D>& outTexture) const noexcept;

    void CopyTexture(ID3D11Texture2D* dst, ID3D11Texture2D* src) const noexcept;

    // Hints DXGI / GPU driver (IDXGIDevice3::Trim) to release transient scratch buffers while paused.
    void Trim() const noexcept;

    [[nodiscard]] ID3D11Device* Device() const noexcept { return device_.Get(); }
    [[nodiscard]] IMFDXGIDeviceManager* DxgiManager() const noexcept { return dxgiManager_.Get(); }
    [[nodiscard]] HRESULT DeviceRemovedReason() const noexcept;

    [[nodiscard]] static bool IsDeviceLostError(HRESULT hr) noexcept;

private:
    Microsoft::WRL::ComPtr<ID3D11Device> device_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context_;
    Microsoft::WRL::ComPtr<IDXGIFactory2> factory_;
    Microsoft::WRL::ComPtr<IMFDXGIDeviceManager> dxgiManager_;
    UINT resetToken_ = 0;
};

} // namespace ipotyva::render
