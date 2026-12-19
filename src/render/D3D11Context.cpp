// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#include "render/D3D11Context.h"

#include "diag/Log.h"

#include <d3d11_4.h>

namespace ipotyva::render
{

D3D11Context::~D3D11Context()
{
    Shutdown();
}

HRESULT D3D11Context::Initialize(const media::MfRuntime& mf) noexcept
{
    Shutdown();

    if (!mf.IsReady())
    {
        return E_UNEXPECTED;
    }

    constexpr D3D_FEATURE_LEVEL kFeatureLevels[] = {
        D3D_FEATURE_LEVEL_11_1,
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_1,
        D3D_FEATURE_LEVEL_10_0,
    };

    UINT flags = D3D11_CREATE_DEVICE_VIDEO_SUPPORT | D3D11_CREATE_DEVICE_BGRA_SUPPORT;
#if defined(IPOTYVA_DEBUG)
    // Enable the D3D debug layer only if installed on the dev machine; fall back silently if absent.
    const UINT debugFlags = flags | D3D11_CREATE_DEVICE_DEBUG;
#endif

    D3D_FEATURE_LEVEL chosenLevel = D3D_FEATURE_LEVEL_11_0;
    HRESULT hr = E_FAIL;

#if defined(IPOTYVA_DEBUG)
    hr = ::D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, debugFlags, kFeatureLevels,
                             ARRAYSIZE(kFeatureLevels), D3D11_SDK_VERSION, &device_, &chosenLevel, &context_);
#endif
    if (FAILED(hr))
    {
        hr = ::D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, flags, kFeatureLevels,
                                 ARRAYSIZE(kFeatureLevels), D3D11_SDK_VERSION, &device_, &chosenLevel,
                                 &context_);
    }

    // Fallback to WARP software adapter (e.g. headless Hyper-V VM with no GPU passthrough).
    if (FAILED(hr))
    {
        IPO_LOG_WARN(L"Hardware D3D11 device creation failed (0x%08lX); trying WARP fallback",
                     static_cast<unsigned long>(hr));
        hr = ::D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                                 kFeatureLevels, ARRAYSIZE(kFeatureLevels), D3D11_SDK_VERSION, &device_,
                                 &chosenLevel, &context_);
    }

    if (FAILED(hr))
    {
        IPO_LOG_ERROR(L"D3D11CreateDevice failed (0x%08lX)", static_cast<unsigned long>(hr));
        return hr;
    }

    // Mandatory: Media Foundation's DXVA decoder threads share this D3D11 device concurrently.
    Microsoft::WRL::ComPtr<ID3D11Multithread> multithread;
    if (SUCCEEDED(device_.As(&multithread)))
    {
        multithread->SetMultithreadProtected(TRUE);
    }

    Microsoft::WRL::ComPtr<IDXGIDevice> dxgiDevice;
    hr = device_.As(&dxgiDevice);
    if (FAILED(hr))
    {
        Shutdown();
        return hr;
    }

    Microsoft::WRL::ComPtr<IDXGIAdapter> adapter;
    hr = dxgiDevice->GetAdapter(&adapter);
    if (FAILED(hr))
    {
        Shutdown();
        return hr;
    }

    DXGI_ADAPTER_DESC adapterDesc{};
    if (SUCCEEDED(adapter->GetDesc(&adapterDesc)))
    {
        IPO_LOG_INFO(L"D3D11 adapter: %s (feature level 0x%X)", adapterDesc.Description,
                     static_cast<unsigned>(chosenLevel));
    }

    hr = adapter->GetParent(IID_PPV_ARGS(&factory_));
    if (FAILED(hr))
    {
        IPO_LOG_ERROR(L"Failed to obtain IDXGIFactory2 (0x%08lX)", static_cast<unsigned long>(hr));
        Shutdown();
        return hr;
    }

    hr = mf.CreateDxgiDeviceManager(&resetToken_, &dxgiManager_);
    if (FAILED(hr))
    {
        IPO_LOG_ERROR(L"MFCreateDXGIDeviceManager failed (0x%08lX)", static_cast<unsigned long>(hr));
        Shutdown();
        return hr;
    }

    hr = dxgiManager_->ResetDevice(device_.Get(), resetToken_);
    if (FAILED(hr))
    {
        IPO_LOG_ERROR(L"IMFDXGIDeviceManager::ResetDevice failed (0x%08lX)", static_cast<unsigned long>(hr));
        Shutdown();
        return hr;
    }

    return S_OK;
}

void D3D11Context::Shutdown() noexcept
{
    DestroySwapChain();
    dxgiManager_.Reset();
    factory_.Reset();
    if (context_)
    {
        context_->ClearState();
        context_->Flush();
        context_.Reset();
    }
    device_.Reset();
    resetToken_ = 0;
}

HRESULT D3D11Context::CreateSwapChain(HWND hwnd, UINT width, UINT height) noexcept
{
    DestroySwapChain();

    if (!device_ || !factory_ || !hwnd || !::IsWindow(hwnd) || width == 0 || height == 0)
    {
        return E_INVALIDARG;
    }

    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Width = width;
    desc.Height = height;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.Stereo = FALSE;
    desc.SampleDesc.Count = 1;
    desc.SampleDesc.Quality = 0;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 2;
    desc.Scaling = DXGI_SCALING_STRETCH;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    desc.Flags = DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;

    Microsoft::WRL::ComPtr<IDXGISwapChain1> swapChain1;
    HRESULT hr =
        factory_->CreateSwapChainForHwnd(device_.Get(), hwnd, &desc, nullptr, nullptr, &swapChain1);
    if (FAILED(hr))
    {
        IPO_LOG_ERROR(L"CreateSwapChainForHwnd(%ux%u) failed (0x%08lX)", width, height,
                      static_cast<unsigned long>(hr));
        return hr;
    }

    // Never allow Alt+Enter or DXGI display mode hijacking on our wallpaper window.
    (void)factory_->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES);

    hr = swapChain1.As(&swapChain_);
    if (FAILED(hr))
    {
        IPO_LOG_ERROR(L"QueryInterface(IDXGISwapChain2) failed (0x%08lX)", static_cast<unsigned long>(hr));
        return hr;
    }

    (void)swapChain_->SetMaximumFrameLatency(1);
    frameLatencyWaitable_.Reset(swapChain_->GetFrameLatencyWaitableObject());
    width_ = width;
    height_ = height;

    IPO_LOG_INFO(L"DXGI flip-model swap chain created (%ux%u, 2 buffers, waitable)", width_, height_);
    return S_OK;
}

void D3D11Context::DestroySwapChain() noexcept
{
    frameLatencyWaitable_.Reset();
    swapChain_.Reset();
    width_ = 0;
    height_ = 0;
}

HRESULT D3D11Context::ResizeSwapChain(UINT width, UINT height) noexcept
{
    if (!swapChain_ || width == 0 || height == 0)
    {
        return E_INVALIDARG;
    }
    if (width == width_ && height == height_)
    {
        return S_OK;
    }

    if (context_)
    {
        context_->ClearState();
        context_->Flush();
    }

    const HRESULT hr = swapChain_->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN,
                                                 DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT);
    if (SUCCEEDED(hr))
    {
        width_ = width;
        height_ = height;
        IPO_LOG_INFO(L"Swap chain resized to %ux%u", width_, height_);
    }
    else
    {
        IPO_LOG_WARN(L"ResizeBuffers(%ux%u) failed (0x%08lX)", width, height, static_cast<unsigned long>(hr));
    }
    return hr;
}

HRESULT D3D11Context::AcquireBackBuffer(Microsoft::WRL::ComPtr<ID3D11Texture2D>& out) const noexcept
{
    if (!swapChain_)
    {
        return E_UNEXPECTED;
    }
    return swapChain_->GetBuffer(0, IID_PPV_ARGS(&out));
}

HRESULT D3D11Context::Present() noexcept
{
    if (!swapChain_)
    {
        return E_UNEXPECTED;
    }
    return swapChain_->Present(1, 0);
}

HRESULT D3D11Context::DeviceRemovedReason() const noexcept
{
    return device_ ? device_->GetDeviceRemovedReason() : S_OK;
}

bool D3D11Context::IsDeviceLostError(HRESULT hr) noexcept
{
    return hr == DXGI_ERROR_DEVICE_REMOVED || hr == DXGI_ERROR_DEVICE_RESET ||
           hr == DXGI_ERROR_DRIVER_INTERNAL_ERROR;
}

} // namespace ipotyva::render
