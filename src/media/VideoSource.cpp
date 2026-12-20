// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#include "media/VideoSource.h"

#include "diag/Log.h"

#include <mferror.h>
#include <oleauto.h>

#include <atomic>
#include <new>
#include <string>

namespace ipotyva::media
{

// Minimal lock-free COM callback for IMFMediaEngineNotify.
class VideoSource::NotifyCallback final : public IMFMediaEngineNotify
{
public:
    explicit NotifyCallback(VideoSource* owner) noexcept : owner_(owner) {}

    void DetachOwner() noexcept { owner_.store(nullptr, std::memory_order_release); }

    // IUnknown
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override
    {
        if (!ppv)
        {
            return E_POINTER;
        }
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IMFMediaEngineNotify))
        {
            *ppv = static_cast<IMFMediaEngineNotify*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    STDMETHODIMP_(ULONG) AddRef() override
    {
        return refCount_.fetch_add(1, std::memory_order_relaxed) + 1;
    }

    STDMETHODIMP_(ULONG) Release() override
    {
        const ULONG remaining = refCount_.fetch_sub(1, std::memory_order_acq_rel) - 1;
        if (remaining == 0)
        {
            delete this;
        }
        return remaining;
    }

    // IMFMediaEngineNotify
    STDMETHODIMP EventNotify(DWORD eventId, DWORD_PTR param1, DWORD param2) override
    {
        if (VideoSource* owner = owner_.load(std::memory_order_acquire))
        {
            owner->OnEngineEvent(eventId, param1, param2);
        }
        return S_OK;
    }

private:
    ~NotifyCallback() = default;

    std::atomic<ULONG> refCount_{1};
    std::atomic<VideoSource*> owner_{nullptr};
};

namespace
{

// Extracts the filename portion to serve as a container/demuxer hint for SetSourceFromByteStream.
std::wstring ExtractFileNameHint(std::wstring_view path)
{
    const std::size_t slash = path.find_last_of(L"\\/");
    const std::wstring_view name = (slash == std::wstring_view::npos) ? path : path.substr(slash + 1);
    return name.empty() ? std::wstring(L"video.mp4") : std::wstring(name);
}

} // namespace

VideoSource::VideoSource() noexcept = default;

VideoSource::~VideoSource()
{
    Shutdown();
}

HRESULT VideoSource::Initialize(const MfRuntime& mf, IMFDXGIDeviceManager* dxgiManager,
                                HANDLE stateWakeEvent) noexcept
{
    Shutdown();

    if (!mf.IsReady() || !dxgiManager)
    {
        return E_INVALIDARG;
    }

    wakeEvent_ = stateWakeEvent;

    Microsoft::WRL::ComPtr<IMFMediaEngineClassFactory> factory;
    HRESULT hr = ::CoCreateInstance(CLSID_MFMediaEngineClassFactory, nullptr, CLSCTX_INPROC_SERVER,
                                    IID_PPV_ARGS(&factory));
    if (FAILED(hr))
    {
        IPO_LOG_ERROR(L"CoCreateInstance(CLSID_MFMediaEngineClassFactory) failed (0x%08lX)",
                      static_cast<unsigned long>(hr));
        return hr;
    }

    Microsoft::WRL::ComPtr<IMFAttributes> attrs;
    hr = mf.CreateAttributes(&attrs, 4);
    if (FAILED(hr))
    {
        IPO_LOG_ERROR(L"MFCreateAttributes failed (0x%08lX)", static_cast<unsigned long>(hr));
        return hr;
    }

    // Construct NotifyCallback with initial refCount = 1 and transfer ownership into ComPtr::Attach.
    callback_.Attach(new (std::nothrow) NotifyCallback(this));
    if (!callback_)
    {
        return E_OUTOFMEMORY;
    }

    hr = attrs->SetUnknown(MF_MEDIA_ENGINE_CALLBACK, callback_.Get());
    if (SUCCEEDED(hr))
    {
        hr = attrs->SetUnknown(MF_MEDIA_ENGINE_DXGI_MANAGER, dxgiManager);
    }
    if (SUCCEEDED(hr))
    {
        hr = attrs->SetUINT32(MF_MEDIA_ENGINE_VIDEO_OUTPUT_FORMAT, DXGI_FORMAT_B8G8R8A8_UNORM);
    }
    if (FAILED(hr))
    {
        IPO_LOG_ERROR(L"Failed to configure Media Engine attributes (0x%08lX)", static_cast<unsigned long>(hr));
        Shutdown();
        return hr;
    }

    // Omitting MF_MEDIA_ENGINE_PLAYBACK_HWND puts the engine in Frame-Server Mode.
    // FORCEMUTE skips WASAPI audio endpoint creation even if the MP4 has an audio track;
    // DISABLE_LOCAL_PLUGINS blocks third-party local Media Foundation plugins.
    constexpr DWORD kCreateFlags = MF_MEDIA_ENGINE_FORCEMUTE | MF_MEDIA_ENGINE_DISABLE_LOCAL_PLUGINS;
    Microsoft::WRL::ComPtr<IMFMediaEngine> baseEngine;
    hr = factory->CreateInstance(kCreateFlags, attrs.Get(), &baseEngine);
    if (FAILED(hr))
    {
        IPO_LOG_ERROR(L"IMFMediaEngineClassFactory::CreateInstance failed (0x%08lX)",
                      static_cast<unsigned long>(hr));
        Shutdown();
        return hr;
    }

    hr = baseEngine.As(&engine_);
    if (FAILED(hr))
    {
        IPO_LOG_ERROR(L"QueryInterface(IMFMediaEngineEx) failed (0x%08lX)", static_cast<unsigned long>(hr));
        Shutdown();
        return hr;
    }

    // v1: always silent, looping, explicit Play() controlled by our renderer/policy.
    (void)engine_->SetMuted(TRUE);
    (void)engine_->SetVolume(0.0);
    (void)engine_->SetLoop(TRUE);
    (void)engine_->SetAutoPlay(FALSE);

    state_.store(VideoState::Empty, std::memory_order_release);
    lastErrorHr_.store(S_OK, std::memory_order_release);
    return S_OK;
}

void VideoSource::Shutdown() noexcept
{
    if (callback_)
    {
        callback_->DetachOwner();
    }
    if (engine_)
    {
        (void)engine_->Shutdown();
        engine_.Reset();
    }
    callback_.Reset();
    wakeEvent_ = nullptr;
    state_.store(VideoState::Empty, std::memory_order_release);
}

HRESULT VideoSource::OpenFile(const MfRuntime& mf, std::wstring_view filePath) noexcept
{
    if (!engine_ || filePath.empty())
    {
        return E_INVALIDARG;
    }

    // Validate local file path and resolve canonical form (rejects non-existent paths early).
    std::wstring pathStr(filePath);
    const DWORD attrs = ::GetFileAttributesW(pathStr.c_str());
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & FILE_ATTRIBUTE_DIRECTORY) != 0)
    {
        IPO_LOG_ERROR(L"Video file does not exist or is a directory: %s", pathStr.c_str());
        state_.store(VideoState::Error, std::memory_order_release);
        lastErrorHr_.store(HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND), std::memory_order_release);
        return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
    }

    Microsoft::WRL::ComPtr<IMFByteStream> byteStream;
    HRESULT hr = mf.CreateFileByteStream(pathStr.c_str(), &byteStream);
    if (FAILED(hr))
    {
        IPO_LOG_ERROR(L"MFCreateFile failed for '%s' (0x%08lX)", pathStr.c_str(),
                      static_cast<unsigned long>(hr));
        state_.store(VideoState::Error, std::memory_order_release);
        lastErrorHr_.store(hr, std::memory_order_release);
        return hr;
    }

    const std::wstring hint = ExtractFileNameHint(filePath);
    BSTR hintBstr = ::SysAllocString(hint.c_str());
    if (!hintBstr)
    {
        return E_OUTOFMEMORY;
    }

    state_.store(VideoState::Loading, std::memory_order_release);
    lastErrorHr_.store(S_OK, std::memory_order_release);
    hr = engine_->SetSourceFromByteStream(byteStream.Get(), hintBstr);
    ::SysFreeString(hintBstr);

    if (FAILED(hr))
    {
        IPO_LOG_ERROR(L"SetSourceFromByteStream failed (0x%08lX)", static_cast<unsigned long>(hr));
        state_.store(VideoState::Error, std::memory_order_release);
        lastErrorHr_.store(hr, std::memory_order_release);
        return hr;
    }

    IPO_LOG_INFO(L"Opening video: %s", pathStr.c_str());
    return S_OK;
}

void VideoSource::Close() noexcept
{
    if (engine_)
    {
        (void)engine_->Pause();
        if (BSTR empty = ::SysAllocString(L""))
        {
            (void)engine_->SetSource(empty);
            ::SysFreeString(empty);
        }
    }
    state_.store(VideoState::Empty, std::memory_order_release);
}

void VideoSource::Play() noexcept
{
    if (engine_ && state_.load(std::memory_order_acquire) == VideoState::Ready)
    {
        const HRESULT hr = engine_->Play();
        if (FAILED(hr))
        {
            IPO_LOG_WARN(L"IMFMediaEngine::Play failed (0x%08lX)", static_cast<unsigned long>(hr));
        }
    }
}

void VideoSource::Pause() noexcept
{
    if (engine_)
    {
        (void)engine_->Pause();
    }
}

HRESULT VideoSource::OnVideoStreamTick(LONGLONG& pts) noexcept
{
    if (!engine_ || state_.load(std::memory_order_acquire) != VideoState::Ready)
    {
        return S_FALSE;
    }
    return engine_->OnVideoStreamTick(&pts);
}

HRESULT VideoSource::TransferFrame(ID3D11Texture2D* targetTexture, const render::VideoRects& rects,
                                   MFARGB borderColor) noexcept
{
    if (!engine_ || !targetTexture)
    {
        return E_INVALIDARG;
    }
    RECT dst = rects.destination;
    return engine_->TransferVideoFrame(targetTexture, &rects.source, &dst, &borderColor);
}

bool VideoSource::QueryNativeSize(std::uint32_t& width, std::uint32_t& height) const noexcept
{
    if (!engine_)
    {
        return false;
    }
    DWORD w = 0;
    DWORD h = 0;
    if (FAILED(engine_->GetNativeVideoSize(&w, &h)) || w == 0 || h == 0)
    {
        return false;
    }
    width = w;
    height = h;
    return true;
}

void VideoSource::OnEngineEvent(DWORD eventId, DWORD_PTR param1, DWORD param2) noexcept
{
    switch (eventId)
    {
    case MF_MEDIA_ENGINE_EVENT_LOADEDMETADATA:
    {
        std::uint32_t w = 0;
        std::uint32_t h = 0;
        if (QueryNativeSize(w, h))
        {
            IPO_LOG_INFO(L"Video metadata loaded: %ux%u", w, h);
        }
        break;
    }

    case MF_MEDIA_ENGINE_EVENT_CANPLAY:
        if (engine_ && !engine_->HasVideo())
        {
            IPO_LOG_ERROR(L"Opened media file has no video stream");
            state_.store(VideoState::Error, std::memory_order_release);
            lastErrorHr_.store(MF_E_INVALIDMEDIATYPE, std::memory_order_release);
        }
        else
        {
            state_.store(VideoState::Ready, std::memory_order_release);
            IPO_LOG_INFO(L"Video ready for playback (DXVA frame-server)");
        }
        if (wakeEvent_)
        {
            ::SetEvent(wakeEvent_);
        }
        break;

    case MF_MEDIA_ENGINE_EVENT_ERROR:
    {
        const auto errCode = static_cast<DWORD>(param1);
        const auto errHr = static_cast<HRESULT>(param2);
        IPO_LOG_ERROR(L"Media Engine error: code=%lu hr=0x%08lX (unsupported codec on LTSC or corrupt file?)",
                      errCode, static_cast<unsigned long>(errHr));
        lastErrorHr_.store(errHr != S_OK ? errHr : E_FAIL, std::memory_order_release);
        state_.store(VideoState::Error, std::memory_order_release);
        if (wakeEvent_)
        {
            ::SetEvent(wakeEvent_);
        }
        break;
    }

    case MF_MEDIA_ENGINE_EVENT_FORMATCHANGE:
        if (wakeEvent_)
        {
            ::SetEvent(wakeEvent_);
        }
        break;

    default:
        break;
    }
}

} // namespace ipotyva::media
