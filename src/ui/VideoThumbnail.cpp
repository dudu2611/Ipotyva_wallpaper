// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#include "ui/VideoThumbnail.h"

#include "diag/Log.h"
#include "util/UniqueHandle.h"

#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <strsafe.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace ipotyva::ui
{
namespace
{

constexpr std::uint32_t kMaxThumbWidth = 384;
constexpr std::uint32_t kMaxThumbHeight = 216;

struct ModuleTraits
{
    using Type = HMODULE;
    static Type Invalid() noexcept { return nullptr; }
    static void Close(Type h) noexcept { (void)::FreeLibrary(h); }
};

using UniqueModule = util::UniqueResource<ModuleTraits>;

std::wstring CodecLabelFromSubtype(const GUID& subtype)
{
    if (subtype == MFVideoFormat_H264 || subtype == MFVideoFormat_H264_ES)
    {
        return L"H.264";
    }
    if (subtype == MFVideoFormat_HEVC || subtype == MFVideoFormat_HEVC_ES)
    {
        return L"HEVC";
    }
    if (subtype == MFVideoFormat_VP90)
    {
        return L"VP9";
    }
    if (subtype == MFVideoFormat_AV1)
    {
        return L"AV1";
    }
    if (subtype == MFVideoFormat_VP80)
    {
        return L"VP8";
    }
    if (subtype == MFVideoFormat_WMV3 || subtype == MFVideoFormat_WVC1)
    {
        return L"WMV";
    }
    if (subtype == MFVideoFormat_MPEG2)
    {
        return L"MPEG-2";
    }
    return L"Video";
}

// Crisp nearest/box downsample into <= 352x198 BGRA with alpha forced opaque.
void DownsampleBgra(const BYTE* src, std::uint32_t srcW, std::uint32_t srcH, std::int32_t srcStride,
                    std::uint32_t& dstW, std::uint32_t& dstH, std::vector<std::uint8_t>& out)
{
    const double scaleX = static_cast<double>(kMaxThumbWidth) / static_cast<double>(srcW);
    const double scaleY = static_cast<double>(kMaxThumbHeight) / static_cast<double>(srcH);
    const double scale = (std::min)(1.0, (std::min)(scaleX, scaleY));
    dstW = (std::max)(1u, static_cast<std::uint32_t>(std::lround(srcW * scale)));
    dstH = (std::max)(1u, static_cast<std::uint32_t>(std::lround(srcH * scale)));
    out.resize(static_cast<std::size_t>(dstW) * dstH * 4);

    const bool bottomUp = srcStride < 0;
    const std::ptrdiff_t absStride = std::abs(srcStride);

    for (std::uint32_t y = 0; y < dstH; ++y)
    {
        const std::uint32_t sy =
            (std::min)(srcH - 1, static_cast<std::uint32_t>((static_cast<std::uint64_t>(y) * srcH) / dstH));
        const std::uint32_t rowIdx = bottomUp ? (srcH - 1 - sy) : sy;
        const BYTE* srcRow = src + static_cast<std::ptrdiff_t>(rowIdx) * absStride;
        std::uint8_t* dstRow = out.data() + static_cast<std::size_t>(y) * dstW * 4;

        for (std::uint32_t x = 0; x < dstW; ++x)
        {
            const std::uint32_t sx =
                (std::min)(srcW - 1, static_cast<std::uint32_t>((static_cast<std::uint64_t>(x) * srcW) / dstW));
            dstRow[x * 4 + 0] = srcRow[sx * 4 + 0];
            dstRow[x * 4 + 1] = srcRow[sx * 4 + 1];
            dstRow[x * 4 + 2] = srcRow[sx * 4 + 2];
            dstRow[x * 4 + 3] = 255;
        }
    }
}

} // namespace

VideoMetadata ExtractVideoMetadataAndThumbnail(std::wstring_view filePath)
{
    VideoMetadata meta{};
    if (filePath.empty())
    {
        return meta;
    }

    const std::wstring pathStr(filePath);
    const std::size_t slash = filePath.find_last_of(L"\\/");
    meta.fileName = (slash == std::wstring_view::npos) ? pathStr : std::wstring(filePath.substr(slash + 1));

    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!::GetFileAttributesExW(pathStr.c_str(), GetFileExInfoStandard, &fad) ||
        (fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
    {
        return meta;
    }
    meta.fileSizeBytes = (static_cast<std::uint64_t>(fad.nFileSizeHigh) << 32) | fad.nFileSizeLow;

    // Dynamically load Media Foundation DLLs from System32 so Windows N/KN editions never fail at launch.
    UniqueModule mfplat{::LoadLibraryExW(L"mfplat.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)};
    UniqueModule mfreadwrite{::LoadLibraryExW(L"mfreadwrite.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32)};
    if (!mfplat || !mfreadwrite)
    {
        return meta;
    }

    using FnMFStartup = HRESULT(STDAPICALLTYPE*)(ULONG, DWORD);
    using FnMFShutdown = HRESULT(STDAPICALLTYPE*)();
    using FnMFCreateAttributes = HRESULT(STDAPICALLTYPE*)(IMFAttributes**, UINT32);
    using FnMFCreateMediaType = HRESULT(STDAPICALLTYPE*)(IMFMediaType**);
    using FnMFCreateSourceReader = HRESULT(STDAPICALLTYPE*)(LPCWSTR, IMFAttributes*, IMFSourceReader**);

    const auto fnStartup = reinterpret_cast<FnMFStartup>(::GetProcAddress(mfplat.Get(), "MFStartup"));
    const auto fnShutdown = reinterpret_cast<FnMFShutdown>(::GetProcAddress(mfplat.Get(), "MFShutdown"));
    const auto fnCreateAttrs =
        reinterpret_cast<FnMFCreateAttributes>(::GetProcAddress(mfplat.Get(), "MFCreateAttributes"));
    const auto fnCreateMediaType =
        reinterpret_cast<FnMFCreateMediaType>(::GetProcAddress(mfplat.Get(), "MFCreateMediaType"));
    const auto fnCreateReader = reinterpret_cast<FnMFCreateSourceReader>(
        ::GetProcAddress(mfreadwrite.Get(), "MFCreateSourceReaderFromURL"));

    if (!fnStartup || !fnShutdown || !fnCreateAttrs || !fnCreateMediaType || !fnCreateReader)
    {
        return meta;
    }

    if (FAILED(fnStartup(MF_VERSION, MFSTARTUP_LITE)))
    {
        return meta;
    }

    {
        Microsoft::WRL::ComPtr<IMFAttributes> attrs;
        if (SUCCEEDED(fnCreateAttrs(&attrs, 1)))
        {
            (void)attrs->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, TRUE);
        }

        Microsoft::WRL::ComPtr<IMFSourceReader> reader;
        if (SUCCEEDED(fnCreateReader(pathStr.c_str(), attrs.Get(), &reader)))
        {
            // Disable all streams except the first video stream.
            (void)reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
            (void)reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), TRUE);

            Microsoft::WRL::ComPtr<IMFMediaType> nativeType;
            if (SUCCEEDED(reader->GetNativeMediaType(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM),
                                                     0, &nativeType)))
            {
                UINT32 w = 0;
                UINT32 h = 0;
                if (SUCCEEDED(::MFGetAttributeSize(nativeType.Get(), MF_MT_FRAME_SIZE, &w, &h)))
                {
                    meta.width = w;
                    meta.height = h;
                }
                // Prefer display aperture when present so macroblock-padded streams (e.g. 1920x1088)
                // report their exact visible resolution (1920x1080).
                MFVideoArea aperture{};
                UINT32 apertureSize = 0;
                if (SUCCEEDED(nativeType->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE,
                                                  reinterpret_cast<UINT8*>(&aperture), sizeof(aperture),
                                                  &apertureSize)) &&
                    apertureSize == sizeof(aperture) && aperture.Area.cx > 0 && aperture.Area.cy > 0)
                {
                    meta.width = static_cast<std::uint32_t>(aperture.Area.cx);
                    meta.height = static_cast<std::uint32_t>(aperture.Area.cy);
                }
                UINT32 num = 0;
                UINT32 den = 0;
                if (SUCCEEDED(::MFGetAttributeRatio(nativeType.Get(), MF_MT_FRAME_RATE, &num, &den)) && den > 0)
                {
                    meta.fps = static_cast<double>(num) / static_cast<double>(den);
                }
                GUID subtype{};
                if (SUCCEEDED(nativeType->GetGUID(MF_MT_SUBTYPE, &subtype)))
                {
                    meta.codec = CodecLabelFromSubtype(subtype);
                }
                meta.valid = (meta.width > 0 && meta.height > 0);
            }

            // Request one RGB32 frame for the static 16:9 thumbnail.
            Microsoft::WRL::ComPtr<IMFMediaType> outType;
            if (meta.valid && SUCCEEDED(fnCreateMediaType(&outType)))
            {
                (void)outType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
                (void)outType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_RGB32);
                if (SUCCEEDED(reader->SetCurrentMediaType(
                        static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), nullptr, outType.Get())))
                {
                    Microsoft::WRL::ComPtr<IMFMediaType> actualType;
                    std::uint32_t bufW = meta.width;
                    std::uint32_t bufH = meta.height;
                    std::int32_t stride = static_cast<std::int32_t>(bufW * 4);
                    if (SUCCEEDED(reader->GetCurrentMediaType(
                            static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), &actualType)))
                    {
                        UINT32 aw = 0;
                        UINT32 ah = 0;
                        if (SUCCEEDED(::MFGetAttributeSize(actualType.Get(), MF_MT_FRAME_SIZE, &aw, &ah)) &&
                            aw > 0 && ah > 0)
                        {
                            bufW = (std::min)(meta.width, aw);
                            bufH = (std::min)(meta.height, ah);
                            stride = static_cast<std::int32_t>(aw * 4);
                        }
                        UINT32 rawStride = 0;
                        if (SUCCEEDED(actualType->GetUINT32(MF_MT_DEFAULT_STRIDE, &rawStride)))
                        {
                            stride = static_cast<std::int32_t>(rawStride);
                        }
                    }

                    // Decode up to a few initial samples until we receive a valid non-empty frame.
                    for (int attempt = 0; attempt < 5; ++attempt)
                    {
                        DWORD flags = 0;
                        LONGLONG ts = 0;
                        Microsoft::WRL::ComPtr<IMFSample> sample;
                        if (FAILED(reader->ReadSample(static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM), 0,
                                                      nullptr, &flags, &ts, &sample)))
                        {
                            break;
                        }
                        if (flags & MF_SOURCE_READERF_ENDOFSTREAM)
                        {
                            break;
                        }
                        if (!sample)
                        {
                            continue;
                        }

                        Microsoft::WRL::ComPtr<IMFMediaBuffer> buf;
                        if (SUCCEEDED(sample->ConvertToContiguousBuffer(&buf)))
                        {
                            BYTE* data = nullptr;
                            DWORD maxLen = 0;
                            DWORD curLen = 0;
                            if (SUCCEEDED(buf->Lock(&data, &maxLen, &curLen)))
                            {
                                const std::size_t absStride = static_cast<std::size_t>(std::abs(stride));
                                const std::size_t required = absStride * bufH;
                                if (data && absStride >= static_cast<std::size_t>(bufW) * 4 && curLen >= required)
                                {
                                    DownsampleBgra(data, bufW, bufH, stride, meta.thumbWidth,
                                                   meta.thumbHeight, meta.thumbBgra);
                                }
                                (void)buf->Unlock();
                            }
                        }
                        if (!meta.thumbBgra.empty())
                        {
                            break;
                        }
                    }
                }
            }
        }
    }

    (void)fnShutdown();
    return meta;
}

std::wstring FormatVideoMetadataLine(const VideoMetadata& meta, bool portugueseDecimal)
{
    wchar_t sizeBuf[64]{};
    const double mb = static_cast<double>(meta.fileSizeBytes) / (1024.0 * 1024.0);
    if (mb >= 1.0)
    {
        (void)::StringCchPrintfW(sizeBuf, ARRAYSIZE(sizeBuf), L"%.1f MB", mb);
    }
    else
    {
        const double kb = static_cast<double>(meta.fileSizeBytes) / 1024.0;
        (void)::StringCchPrintfW(sizeBuf, ARRAYSIZE(sizeBuf), L"%.0f KB", kb);
    }
    if (portugueseDecimal)
    {
        for (wchar_t* p = sizeBuf; *p != L'\0'; ++p)
        {
            if (*p == L'.')
            {
                *p = L',';
            }
        }
    }

    wchar_t out[256]{};
    if (meta.valid)
    {
        const int fpsRounded = static_cast<int>(std::lround(meta.fps));
        if (fpsRounded > 0)
        {
            (void)::StringCchPrintfW(out, ARRAYSIZE(out), L"%u\x00D7%u \x00B7 %d fps \x00B7 %s \x00B7 %s",
                                     meta.width, meta.height, fpsRounded, meta.codec.c_str(), sizeBuf);
        }
        else
        {
            (void)::StringCchPrintfW(out, ARRAYSIZE(out), L"%u\x00D7%u \x00B7 %s \x00B7 %s", meta.width,
                                     meta.height, meta.codec.c_str(), sizeBuf);
        }
    }
    else
    {
        (void)::StringCchCopyW(out, ARRAYSIZE(out), sizeBuf);
    }
    return out;
}

} // namespace ipotyva::ui
