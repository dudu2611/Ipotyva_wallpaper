// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
//
// Dynamic loader for Windows Media Foundation (mfplat.dll).
// Avoids a static import dependency on mfplat.dll so Windows N / KN editions (which omit
// Media Foundation unless the Media Feature Pack is installed) fail gracefully instead of
// aborting with a loader dialog before wWinMain runs.
#pragma once

#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>

namespace ipotyva::media
{

enum class MfInitResult
{
    Ok,
    MissingMediaFeaturePack, // mfplat.dll absent (Windows N / KN edition)
    StartupFailed,
};

class MfRuntime
{
public:
    MfRuntime() = default;
    ~MfRuntime();

    MfRuntime(const MfRuntime&) = delete;
    MfRuntime& operator=(const MfRuntime&) = delete;

    [[nodiscard]] MfInitResult Initialize() noexcept;
    void Shutdown() noexcept;
    [[nodiscard]] bool IsReady() const noexcept { return started_; }

    // Bound exports from mfplat.dll (valid only when IsReady() == true).
    [[nodiscard]] HRESULT CreateAttributes(IMFAttributes** out, UINT32 initialSize) const noexcept;
    [[nodiscard]] HRESULT CreateDxgiDeviceManager(UINT* resetToken, IMFDXGIDeviceManager** out) const noexcept;
    [[nodiscard]] HRESULT CreateFileByteStream(const wchar_t* filePath, IMFByteStream** out) const noexcept;

private:
    using FnMFStartup = HRESULT(STDAPICALLTYPE*)(ULONG, DWORD);
    using FnMFShutdown = HRESULT(STDAPICALLTYPE*)();
    using FnMFCreateAttributes = HRESULT(STDAPICALLTYPE*)(IMFAttributes**, UINT32);
    using FnMFCreateDXGIDeviceManager = HRESULT(STDAPICALLTYPE*)(UINT*, IMFDXGIDeviceManager**);
    using FnMFCreateFile = HRESULT(STDAPICALLTYPE*)(MF_FILE_ACCESSMODE, MF_FILE_OPENMODE, MF_FILE_FLAGS, LPCWSTR,
                                                    IMFByteStream**);

    HMODULE mfplat_ = nullptr;
    FnMFStartup fnStartup_ = nullptr;
    FnMFShutdown fnShutdown_ = nullptr;
    FnMFCreateAttributes fnCreateAttributes_ = nullptr;
    FnMFCreateDXGIDeviceManager fnCreateDxgiDeviceManager_ = nullptr;
    FnMFCreateFile fnCreateFile_ = nullptr;
    bool started_ = false;
};

} // namespace ipotyva::media
