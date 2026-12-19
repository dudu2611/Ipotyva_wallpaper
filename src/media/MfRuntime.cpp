// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#include "media/MfRuntime.h"

#include "diag/Log.h"

namespace ipotyva::media
{

MfRuntime::~MfRuntime()
{
    Shutdown();
}

MfInitResult MfRuntime::Initialize() noexcept
{
    if (started_)
    {
        return MfInitResult::Ok;
    }

    // Strictly load from System32 (consistent with ApplyProcessHardening).
    mfplat_ = ::LoadLibraryExW(L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!mfplat_)
    {
        const DWORD err = ::GetLastError();
        IPO_LOG_ERROR(L"mfplat.dll could not be loaded (error %lu). On Windows N/KN editions, install the Media Feature Pack.",
                      err);
        return MfInitResult::MissingMediaFeaturePack;
    }

    fnStartup_ = reinterpret_cast<FnMFStartup>(::GetProcAddress(mfplat_, "MFStartup"));
    fnShutdown_ = reinterpret_cast<FnMFShutdown>(::GetProcAddress(mfplat_, "MFShutdown"));
    fnCreateAttributes_ = reinterpret_cast<FnMFCreateAttributes>(::GetProcAddress(mfplat_, "MFCreateAttributes"));
    fnCreateDxgiDeviceManager_ =
        reinterpret_cast<FnMFCreateDXGIDeviceManager>(::GetProcAddress(mfplat_, "MFCreateDXGIDeviceManager"));
    fnCreateFile_ = reinterpret_cast<FnMFCreateFile>(::GetProcAddress(mfplat_, "MFCreateFile"));

    if (!fnStartup_ || !fnShutdown_ || !fnCreateAttributes_ || !fnCreateDxgiDeviceManager_ || !fnCreateFile_)
    {
        IPO_LOG_ERROR(L"mfplat.dll is missing required Media Foundation exports");
        Shutdown();
        return MfInitResult::MissingMediaFeaturePack;
    }

    const HRESULT hr = fnStartup_(MF_VERSION, MFSTARTUP_LITE);
    if (FAILED(hr))
    {
        IPO_LOG_ERROR(L"MFStartup failed (0x%08lX)", static_cast<unsigned long>(hr));
        Shutdown();
        return MfInitResult::StartupFailed;
    }

    started_ = true;
    IPO_LOG_INFO(L"Media Foundation initialized (MFSTARTUP_LITE)");
    return MfInitResult::Ok;
}

void MfRuntime::Shutdown() noexcept
{
    if (started_ && fnShutdown_)
    {
        (void)fnShutdown_();
    }
    started_ = false;
    fnStartup_ = nullptr;
    fnShutdown_ = nullptr;
    fnCreateAttributes_ = nullptr;
    fnCreateDxgiDeviceManager_ = nullptr;
    fnCreateFile_ = nullptr;

    if (mfplat_)
    {
        ::FreeLibrary(mfplat_);
        mfplat_ = nullptr;
    }
}

HRESULT MfRuntime::CreateAttributes(IMFAttributes** out, UINT32 initialSize) const noexcept
{
    if (!started_ || !fnCreateAttributes_)
    {
        return E_UNEXPECTED;
    }
    return fnCreateAttributes_(out, initialSize);
}

HRESULT MfRuntime::CreateDxgiDeviceManager(UINT* resetToken, IMFDXGIDeviceManager** out) const noexcept
{
    if (!started_ || !fnCreateDxgiDeviceManager_)
    {
        return E_UNEXPECTED;
    }
    return fnCreateDxgiDeviceManager_(resetToken, out);
}

HRESULT MfRuntime::CreateFileByteStream(const wchar_t* filePath, IMFByteStream** out) const noexcept
{
    if (!started_ || !fnCreateFile_)
    {
        return E_UNEXPECTED;
    }
    return fnCreateFile_(MF_ACCESSMODE_READ, MF_OPENMODE_FAIL_IF_NOT_EXIST, MF_FILEFLAGS_NONE, filePath, out);
}

} // namespace ipotyva::media
