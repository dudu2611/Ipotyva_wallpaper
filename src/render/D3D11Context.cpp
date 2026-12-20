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

    const UINT flags = D3D11_CREATE_DEVICE_VIDEO_SUPPORT | D3D11_CREATE_DEVICE_BGRA_SUPPORT;
#if defined(IPOTYVA_DEBUG)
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

HRESULT D3D11Context::CreateSwapChain(HWND hwnd, UINT width, UINT height,
                                      Microsoft::WRL::ComPtr<IDXGISwapChain2>& outSwapChain,
                                      util::UniqueHandle& outLatencyWaitable) const noexcept
{
    outSwapChain.Reset();
    outLatencyWaitable.Reset();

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

    // Never allow Alt+Enter or DXGI display mode hijacking on wallpaper surfaces.
    (void)factory_->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES);

    Microsoft::WRL::ComPtr<IDXGISwapChain2> swapChain2;
    hr = swapChain1.As(&swapChain2);
    if (FAILED(hr))
    {
        IPO_LOG_ERROR(L"QueryInterface(IDXGISwapChain2) failed (0x%08lX)", static_cast<unsigned long>(hr));
        return hr;
    }

    (void)swapChain2->SetMaximumFrameLatency(1);
    outLatencyWaitable.Reset(swapChain2->GetFrameLatencyWaitableObject());
    outSwapChain = std::move(swapChain2);

    IPO_LOG_INFO(L"DXGI flip-model swap chain created (%ux%u, 2 buffers, waitable)", width, height);
    return S_OK;
}

HRESULT D3D11Context::ResizeSwapChain(IDXGISwapChain2* swapChain, UINT width, UINT height) const noexcept
{
    if (!swapChain || width == 0 || height == 0)
    {
        return E_INVALIDARG;
    }

    if (context_)
    {
        context_->ClearState();
        context_->Flush();
    }

    const HRESULT hr = swapChain->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN,
                                                DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT);
    if (SUCCEEDED(hr))
    {
        IPO_LOG_INFO(L"Swap chain resized to %ux%u", width, height);
    }
    else
    {
        IPO_LOG_WARN(L"ResizeBuffers(%ux%u) failed (0x%08lX)", width, height, static_cast<unsigned long>(hr));
    }
    return hr;
}

HRESULT D3D11Context::CreateRenderTexture(UINT width, UINT height,
                                          Microsoft::WRL::ComPtr<ID3D11Texture2D>& outTexture) const noexcept
{
    outTexture.Reset();
    if (!device_ || width == 0 || height == 0)
    {
        return E_INVALIDARG;
    }

    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = width;
    desc.Height = height;
    desc.MipLevels = 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.SampleDesc.Quality = 0;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    desc.CPUAccessFlags = 0;
    desc.MiscFlags = 0;

    const HRESULT hr = device_->CreateTexture2D(&desc, nullptr, &outTexture);
    if (FAILED(hr))
    {
        IPO_LOG_ERROR(L"CreateTexture2D(%ux%u) staging frame texture failed (0x%08lX)", width, height,
                      static_cast<unsigned long>(hr));
    }
    return hr;
}

void D3D11Context::CopyTexture(ID3D11Texture2D* dst, ID3D11Texture2D* src) const noexcept
{
    if (context_ && dst && src)
    {
        context_->CopyResource(dst, src);
    }
}

void D3D11Context::Trim() const noexcept
{
    if (!device_)
    {
        return;
    }
    if (context_)
    {
        context_->Flush();
    }
    Microsoft::WRL::ComPtr<IDXGIDevice3> dxgiDevice3;
    if (SUCCEEDED(device_.As(&dxgiDevice3)))
    {
        dxgiDevice3->Trim();
    }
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
