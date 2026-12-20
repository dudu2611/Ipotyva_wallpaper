// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#include "ui/SettingsWindow.h"

#include "Version.h"
#include "diag/Log.h"
#include "resource.h"

#include <shobjidl.h>
#include <strsafe.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace ipotyva::ui
{
namespace
{

constexpr wchar_t kSettingsWindowClass[] = L"Ipotyva.SettingsWindow.{7C3B2E4A-9F1D-4E6B-A8C5-2D0F7B91E364}";
constexpr float kClientWidthDip = 520.0f;
constexpr float kClientHeightDip = 702.0f;
constexpr float kMargin = 20.0f;
constexpr float kCardRadius = 8.0f;
constexpr float kControlRadius = 4.0f;

// Layout Y coordinates in DIPs (exact 4-DIP grid matching docs/DESIGN.pt-BR.md).
constexpr float kCard1Top = 94.0f;
constexpr float kCard1Bottom = 258.0f;
constexpr float kCard2Top = 286.0f;
constexpr float kCard2Bottom = 370.0f;
constexpr float kCard3Top = 398.0f;
constexpr float kCard3Bottom = 556.0f;
constexpr float kCard4Top = 584.0f;
constexpr float kCard4Bottom = 664.0f;
constexpr float kFooterTop = 672.0f;

// Crisp 16:9 thumbnail (192x108 DIP) vertically centered inside Card 1.
constexpr D2D1_RECT_F kThumbRect = {kMargin + 14.0f, kCard1Top + 28.0f, kMargin + 14.0f + 192.0f,
                                    kCard1Top + 28.0f + 108.0f};

struct MenuTraits
{
    using Type = HMENU;
    static Type Invalid() noexcept { return nullptr; }
    static void Close(Type h) noexcept { (void)::DestroyMenu(h); }
};

using UniqueMenu = util::UniqueResource<MenuTraits>;

struct DcTraits
{
    using Type = HDC;
    static Type Invalid() noexcept { return nullptr; }
    static void Close(Type h) noexcept { (void)::DeleteDC(h); }
};

struct BitmapTraits
{
    using Type = HBITMAP;
    static Type Invalid() noexcept { return nullptr; }
    static void Close(Type h) noexcept { (void)::DeleteObject(h); }
};

using UniqueDc = util::UniqueResource<DcTraits>;
using UniqueBitmap = util::UniqueResource<BitmapTraits>;

bool PointInRect(const D2D1_RECT_F& r, float x, float y) noexcept
{
    return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}

std::wstring QuerySystemUiFontName() noexcept
{
    NONCLIENTMETRICSW ncm{};
    ncm.cbSize = sizeof(ncm);
    if (::SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(ncm), &ncm, 0) &&
        ncm.lfMessageFont.lfFaceName[0] != L'\0')
    {
        return ncm.lfMessageFont.lfFaceName;
    }
    return L"Segoe UI";
}

// Extracts premultiplied BGRA pixels from an HICON via a 32-bit DIB section (zero WIC dependency).
bool ExtractIconBgra(HICON icon, UINT size, std::vector<std::uint8_t>& outPixels)
{
    if (!icon || size == 0)
    {
        return false;
    }

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = static_cast<LONG>(size);
    bmi.bmiHeader.biHeight = -static_cast<LONG>(size); // top-down
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    UniqueDc memDc{::CreateCompatibleDC(nullptr)};
    if (!memDc)
    {
        return false;
    }
    UniqueBitmap dib{::CreateDIBSection(memDc.Get(), &bmi, DIB_RGB_COLORS, &bits, nullptr, 0)};
    if (!dib || !bits)
    {
        return false;
    }

    const HGDIOBJ prev = ::SelectObject(memDc.Get(), dib.Get());
    const std::size_t byteCount = static_cast<std::size_t>(size) * size * 4;
    std::memset(bits, 0, byteCount);
    (void)::DrawIconEx(memDc.Get(), 0, 0, icon, static_cast<int>(size), static_cast<int>(size), 0, nullptr,
                       DI_NORMAL);
    ::SelectObject(memDc.Get(), prev);

    // DrawIconEx writes straight BGRA into the DIB; copy and premultiply RGB by alpha for Direct2D.
    outPixels.resize(byteCount);
    std::memcpy(outPixels.data(), bits, byteCount);
    for (std::size_t i = 0; i + 3 < outPixels.size(); i += 4)
    {
        const std::uint32_t a = outPixels[i + 3];
        outPixels[i + 0] = static_cast<std::uint8_t>((outPixels[i + 0] * a + 127) / 255);
        outPixels[i + 1] = static_cast<std::uint8_t>((outPixels[i + 1] * a + 127) / 255);
        outPixels[i + 2] = static_cast<std::uint8_t>((outPixels[i + 2] * a + 127) / 255);
    }
    return true;
}

} // namespace

SettingsWindow::~SettingsWindow()
{
    Destroy();
}

void SettingsWindow::Show(HINSTANCE instance, const SettingsViewState& state,
                          const SettingsCallbacks& callbacks) noexcept
{
    state_ = state;
    callbacks_ = callbacks;
    thumbDirty_ = true;

    if (!EnsureCreated(instance))
    {
        return;
    }

    RefreshTheme();
    ::ShowWindow(hwnd_.Get(), SW_SHOWNORMAL);
    ::SetForegroundWindow(hwnd_.Get());
    ::InvalidateRect(hwnd_.Get(), nullptr, FALSE);
}

void SettingsWindow::Hide() noexcept
{
    if (hwnd_ && ::IsWindow(hwnd_.Get()))
    {
        ::ShowWindow(hwnd_.Get(), SW_HIDE);
    }
    // Release Direct2D GPU/RAM resources while Settings is hidden; recreated lazily on next Show().
    DiscardRenderTarget();
}

void SettingsWindow::Destroy() noexcept
{
    DiscardRenderTarget();
    fmtButton_.Reset();
    fmtSmallSingle_.Reset();
    fmtSmallWrap_.Reset();
    fmtSmall_.Reset();
    fmtCardTitle_.Reset();
    fmtBody_.Reset();
    fmtSection_.Reset();
    fmtTitle_.Reset();
    dwriteFactory_.Reset();
    d2dFactory_.Reset();
    if (hwnd_ && ::IsWindow(hwnd_.Get()))
    {
        hwnd_.Reset();
    }
    else
    {
        (void)hwnd_.Release();
    }
}

void SettingsWindow::UpdateState(const SettingsViewState& state, bool thumbnailChanged) noexcept
{
    const bool langChanged = state_.config.language != state.config.language;
    state_ = state;
    if (thumbnailChanged)
    {
        thumbDirty_ = true;
    }
    if (hwnd_ && ::IsWindow(hwnd_.Get()))
    {
        if (langChanged)
        {
            ::SetWindowTextW(hwnd_.Get(), i18n::Tr(state_.config.language, i18n::StringId::AppTitle));
        }
        ::InvalidateRect(hwnd_.Get(), nullptr, FALSE);
    }
}

void SettingsWindow::RefreshTheme() noexcept
{
    theme_ = QueryThemePalette();
    if (hwnd_ && ::IsWindow(hwnd_.Get()))
    {
        micaActive_ = ApplyWindowBackdropAndFrame(hwnd_.Get(), theme_);
        ::InvalidateRect(hwnd_.Get(), nullptr, FALSE);
    }
}

bool SettingsWindow::IsVisible() const noexcept
{
    return hwnd_ && ::IsWindow(hwnd_.Get()) && ::IsWindowVisible(hwnd_.Get()) != FALSE;
}

std::wstring SettingsWindow::PickVideoFile(HWND owner, i18n::Language language) noexcept
{
    Microsoft::WRL::ComPtr<IFileOpenDialog> dlg;
    if (FAILED(::CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg))))
    {
        return {};
    }

    DWORD options = 0;
    if (SUCCEEDED(dlg->GetOptions(&options)))
    {
        (void)dlg->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST);
    }

    const COMDLG_FILTERSPEC filters[] = {
        {i18n::Tr(language, i18n::StringId::DialogVideoFilter), L"*.mp4;*.m4v;*.mov;*.mkv;*.webm;*.wmv"},
        {i18n::Tr(language, i18n::StringId::DialogAllFilesFilter), L"*.*"},
    };
    (void)dlg->SetFileTypes(ARRAYSIZE(filters), filters);
    (void)dlg->SetFileTypeIndex(1);
    (void)dlg->SetTitle(i18n::Tr(language, i18n::StringId::DialogOpenTitle));

    if (FAILED(dlg->Show(owner)))
    {
        return {};
    }

    Microsoft::WRL::ComPtr<IShellItem> item;
    if (FAILED(dlg->GetResult(&item)) || !item)
    {
        return {};
    }

    PWSTR filePath = nullptr;
    if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &filePath)) || !filePath)
    {
        return {};
    }
    std::wstring result(filePath);
    ::CoTaskMemFree(filePath);
    return result;
}

bool SettingsWindow::EnsureCreated(HINSTANCE instance) noexcept
{
    instance_ = instance;
    if (hwnd_ && ::IsWindow(hwnd_.Get()))
    {
        return true;
    }

    if (!EnsureD2DFactories())
    {
        return false;
    }

    if (!classRegistered_)
    {
        WNDCLASSEXW existing{};
        existing.cbSize = sizeof(existing);
        if (::GetClassInfoExW(instance_, kSettingsWindowClass, &existing))
        {
            classRegistered_ = true;
        }
        else
        {
            WNDCLASSEXW wc{};
            wc.cbSize = sizeof(wc);
            wc.style = CS_HREDRAW | CS_VREDRAW;
            wc.lpfnWndProc = &SettingsWindow::WndProc;
            wc.hInstance = instance_;
            wc.hIcon = static_cast<HICON>(
                ::LoadImageW(instance_, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR));
            wc.hIconSm = static_cast<HICON>(
                ::LoadImageW(instance_, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR));
            wc.hCursor = ::LoadCursorW(nullptr, IDC_ARROW);
            wc.hbrBackground = nullptr;
            wc.lpszClassName = kSettingsWindowClass;
            if (!::RegisterClassExW(&wc))
            {
                IPO_LOG_ERROR(L"RegisterClassExW(SettingsWindow) failed (error %lu)", ::GetLastError());
                return false;
            }
            classRegistered_ = true;
        }
    }

    // Center on the monitor currently holding the cursor.
    POINT cursor{};
    ::GetCursorPos(&cursor);
    const HMONITOR mon = ::MonitorFromPoint(cursor, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    ::GetMonitorInfoW(mon, &mi);

    const DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    const HWND created = ::CreateWindowExW(0, kSettingsWindowClass,
                                           i18n::Tr(state_.config.language, i18n::StringId::AppTitle), style,
                                           CW_USEDEFAULT, CW_USEDEFAULT, 540, 740, nullptr, nullptr,
                                           instance_, this);
    if (!created)
    {
        IPO_LOG_ERROR(L"CreateWindowExW(SettingsWindow) failed (error %lu)", ::GetLastError());
        return false;
    }

    dpi_ = ::GetDpiForWindow(created);
    if (dpi_ == 0)
    {
        dpi_ = 96;
    }

    RECT rc{0, 0, ::MulDiv(static_cast<int>(kClientWidthDip), static_cast<int>(dpi_), 96),
            ::MulDiv(static_cast<int>(kClientHeightDip), static_cast<int>(dpi_), 96)};
    (void)::AdjustWindowRectExForDpi(&rc, style, FALSE, 0, dpi_);
    const int winW = rc.right - rc.left;
    const int winH = rc.bottom - rc.top;
    const int x = mi.rcWork.left + ((mi.rcWork.right - mi.rcWork.left) - winW) / 2;
    const int y = mi.rcWork.top + ((mi.rcWork.bottom - mi.rcWork.top) - winH) / 2;
    ::SetWindowPos(created, nullptr, x, y, winW, winH, SWP_NOZORDER | SWP_NOACTIVATE);

    LayoutControls();
    return true;
}

bool SettingsWindow::EnsureD2DFactories() noexcept
{
    if (!d2dFactory_)
    {
        if (FAILED(::D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, IID_PPV_ARGS(&d2dFactory_))))
        {
            return false;
        }
    }
    if (!dwriteFactory_)
    {
        if (FAILED(::DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                         reinterpret_cast<IUnknown**>(dwriteFactory_.GetAddressOf()))))
        {
            return false;
        }
        UpdateTextFormats();
    }
    return true;
}

void SettingsWindow::UpdateTextFormats() noexcept
{
    if (!dwriteFactory_)
    {
        return;
    }

    const std::wstring font = QuerySystemUiFontName();
    const wchar_t* face = font.c_str();

    auto makeFmt = [&](float size, DWRITE_FONT_WEIGHT weight, DWRITE_TEXT_ALIGNMENT align,
                       DWRITE_PARAGRAPH_ALIGNMENT valign, bool singleLineEllipsis,
                       Microsoft::WRL::ComPtr<IDWriteTextFormat>& out) {
        out.Reset();
        if (SUCCEEDED(dwriteFactory_->CreateTextFormat(face, nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                                       DWRITE_FONT_STRETCH_NORMAL, size, L"", &out)))
        {
            (void)out->SetTextAlignment(align);
            (void)out->SetParagraphAlignment(valign);
            if (singleLineEllipsis)
            {
                (void)out->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
                DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
                Microsoft::WRL::ComPtr<IDWriteInlineObject> ellipsis;
                if (SUCCEEDED(dwriteFactory_->CreateEllipsisTrimmingSign(out.Get(), &ellipsis)))
                {
                    (void)out->SetTrimming(&trim, ellipsis.Get());
                }
            }
        }
    };

    makeFmt(20.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER, true, fmtTitle_);
    makeFmt(11.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER, true, fmtSection_);
    makeFmt(13.5f, DWRITE_FONT_WEIGHT_REGULAR, DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER, true, fmtBody_);
    makeFmt(14.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_NEAR, true, fmtCardTitle_);
    makeFmt(12.0f, DWRITE_FONT_WEIGHT_REGULAR, DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER, true, fmtSmall_);
    makeFmt(12.0f, DWRITE_FONT_WEIGHT_REGULAR, DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_NEAR, false, fmtSmallWrap_);
    makeFmt(12.0f, DWRITE_FONT_WEIGHT_REGULAR, DWRITE_TEXT_ALIGNMENT_LEADING,
            DWRITE_PARAGRAPH_ALIGNMENT_NEAR, true, fmtSmallSingle_);
    makeFmt(13.0f, DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_TEXT_ALIGNMENT_CENTER,
            DWRITE_PARAGRAPH_ALIGNMENT_CENTER, true, fmtButton_);
}

bool SettingsWindow::EnsureRenderTarget() noexcept
{
    if (rt_)
    {
        return true;
    }
    if (!hwnd_ || !d2dFactory_)
    {
        return false;
    }

    RECT rc{};
    if (!::GetClientRect(hwnd_.Get(), &rc))
    {
        return false;
    }
    const UINT w = static_cast<UINT>((std::max)(1L, rc.right - rc.left));
    const UINT h = static_cast<UINT>((std::max)(1L, rc.bottom - rc.top));

    const D2D1_RENDER_TARGET_PROPERTIES rtProps = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        static_cast<float>(dpi_), static_cast<float>(dpi_));

    const D2D1_HWND_RENDER_TARGET_PROPERTIES hwndProps =
        D2D1::HwndRenderTargetProperties(hwnd_.Get(), D2D1::SizeU(w, h), D2D1_PRESENT_OPTIONS_NONE);

    if (FAILED(d2dFactory_->CreateHwndRenderTarget(rtProps, hwndProps, &rt_)))
    {
        return false;
    }

    rt_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    (void)rt_->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f), &brush_);
    RebuildAppIconBitmap();
    thumbDirty_ = true;
    return true;
}

void SettingsWindow::DiscardRenderTarget() noexcept
{
    thumbBitmap_.Reset();
    appIconBitmap_.Reset();
    brush_.Reset();
    rt_.Reset();
}

void SettingsWindow::RebuildAppIconBitmap() noexcept
{
    appIconBitmap_.Reset();
    if (!rt_ || !instance_)
    {
        return;
    }

    constexpr UINT kIconPx = 64;
    UniqueIcon icon{static_cast<HICON>(
        ::LoadImageW(instance_, MAKEINTRESOURCEW(IDI_APP), IMAGE_ICON, kIconPx, kIconPx, LR_DEFAULTCOLOR))};
    std::vector<std::uint8_t> pixels;
    if (ExtractIconBgra(icon.Get(), kIconPx, pixels))
    {
        const D2D1_BITMAP_PROPERTIES props = D2D1::BitmapProperties(
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        (void)rt_->CreateBitmap(D2D1::SizeU(kIconPx, kIconPx), pixels.data(), kIconPx * 4, props,
                                &appIconBitmap_);
    }
}

void SettingsWindow::RebuildThumbBitmap() noexcept
{
    thumbBitmap_.Reset();
    thumbDirty_ = false;
    if (!rt_ || state_.videoMeta.thumbBgra.empty() || state_.videoMeta.thumbWidth == 0 ||
        state_.videoMeta.thumbHeight == 0)
    {
        return;
    }

    const D2D1_BITMAP_PROPERTIES props =
        D2D1::BitmapProperties(D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE));
    (void)rt_->CreateBitmap(D2D1::SizeU(state_.videoMeta.thumbWidth, state_.videoMeta.thumbHeight),
                            state_.videoMeta.thumbBgra.data(), state_.videoMeta.thumbWidth * 4, props,
                            &thumbBitmap_);
}

void SettingsWindow::LayoutControls() noexcept
{
    const float cardLeft = kMargin;
    const float cardRight = kClientWidthDip - kMargin;
    const float rightColLeft = kThumbRect.right + 16.0f;
    const float rightColRight = cardRight - 14.0f;
    const float rightColW = rightColRight - rightColLeft;

    controlRects_[static_cast<std::size_t>(ControlId::ChooseVideo)] = {rightColLeft, kCard1Top + 82.0f,
                                                                       rightColRight, kCard1Top + 114.0f};
    const float halfGap = 8.0f;
    const float halfW = (rightColW - halfGap) * 0.5f;
    controlRects_[static_cast<std::size_t>(ControlId::PauseResume)] = {rightColLeft, kCard1Top + 122.0f,
                                                                       rightColLeft + halfW, kCard1Top + 150.0f};
    controlRects_[static_cast<std::size_t>(ControlId::RemoveVideo)] = {
        rightColLeft + halfW + halfGap, kCard1Top + 122.0f, rightColRight, kCard1Top + 150.0f};

    // Card 2: Display scale dropdown
    controlRects_[static_cast<std::size_t>(ControlId::ScaleDropdown)] = {cardRight - 220.0f, kCard2Top + 14.0f,
                                                                         cardRight - 14.0f, kCard2Top + 44.0f};

    // Card 3: Power & auto-pause checkboxes
    controlRects_[static_cast<std::size_t>(ControlId::CheckFullscreen)] = {cardLeft + 14.0f, kCard3Top + 12.0f,
                                                                           cardRight - 14.0f, kCard3Top + 40.0f};
    controlRects_[static_cast<std::size_t>(ControlId::CheckMaximized)] = {cardLeft + 14.0f, kCard3Top + 42.0f,
                                                                          cardRight - 14.0f, kCard3Top + 70.0f};
    controlRects_[static_cast<std::size_t>(ControlId::CheckBattery)] = {cardLeft + 14.0f, kCard3Top + 72.0f,
                                                                        cardRight - 14.0f, kCard3Top + 100.0f};
    controlRects_[static_cast<std::size_t>(ControlId::CheckRdp)] = {cardLeft + 14.0f, kCard3Top + 102.0f,
                                                                    cardRight - 14.0f, kCard3Top + 130.0f};

    // Card 4: System autostart & language dropdown
    controlRects_[static_cast<std::size_t>(ControlId::CheckAutostart)] = {cardLeft + 14.0f, kCard4Top + 10.0f,
                                                                          cardRight - 14.0f, kCard4Top + 38.0f};
    controlRects_[static_cast<std::size_t>(ControlId::LanguageDropdown)] = {
        cardRight - 220.0f, kCard4Top + 44.0f, cardRight - 14.0f, kCard4Top + 72.0f};

    // Footer links (3 balanced clickable zones centered in 520 DIP client width)
    controlRects_[static_cast<std::size_t>(ControlId::LinkDataFolder)] = {82.0f, kFooterTop, 196.0f,
                                                                          kFooterTop + 22.0f};
    controlRects_[static_cast<std::size_t>(ControlId::LinkRestoreWallpaper)] = {206.0f, kFooterTop, 346.0f,
                                                                                kFooterTop + 22.0f};
    controlRects_[static_cast<std::size_t>(ControlId::LinkAbout)] = {356.0f, kFooterTop, 438.0f,
                                                                     kFooterTop + 22.0f};
}

void SettingsWindow::DrawCard(const D2D1_RECT_F& rect) noexcept
{
    const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(rect, kCardRadius, kCardRadius);
    brush_->SetColor(theme_.cardBg);
    rt_->FillRoundedRectangle(rr, brush_.Get());
    brush_->SetColor(theme_.cardBorder);
    rt_->DrawRoundedRectangle(rr, brush_.Get(), 1.0f);
}

void SettingsWindow::DrawButton(ControlId id, const wchar_t* label, bool primary, bool enabled) noexcept
{
    const D2D1_RECT_F& r = controlRects_[static_cast<std::size_t>(id)];
    const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(r, kControlRadius, kControlRadius);

    D2D1_COLOR_F bg = primary ? theme_.accent : theme_.controlBg;
    D2D1_COLOR_F fg = primary ? theme_.accentText : theme_.textPrimary;
    if (!enabled)
    {
        bg.a *= 0.45f;
        fg = theme_.textSecondary;
        fg.a *= 0.55f;
    }
    else if (pressed_ == id)
    {
        bg = primary ? theme_.accentPressed : theme_.controlPressedBg;
    }
    else if (hovered_ == id)
    {
        bg = primary ? theme_.accentHover : theme_.controlHoverBg;
    }

    brush_->SetColor(bg);
    rt_->FillRoundedRectangle(rr, brush_.Get());

    if (!primary || theme_.highContrast)
    {
        D2D1_COLOR_F border = theme_.controlBorder;
        if (!enabled)
        {
            border.a *= 0.45f;
        }
        brush_->SetColor(border);
        rt_->DrawRoundedRectangle(rr, brush_.Get(), 1.0f);
    }

    if (focused_ == id && enabled)
    {
        brush_->SetColor(theme_.textPrimary);
        const D2D1_RECT_F focusRect = {r.left - 2.0f, r.top - 2.0f, r.right + 2.0f, r.bottom + 2.0f};
        rt_->DrawRoundedRectangle(D2D1::RoundedRect(focusRect, kControlRadius + 1.5f, kControlRadius + 1.5f),
                                  brush_.Get(), 1.5f);
    }

    brush_->SetColor(fg);
    if (fmtButton_)
    {
        const D2D1_RECT_F textRect = {r.left + 8.0f, r.top, r.right - 8.0f, r.bottom};
        rt_->DrawTextW(label, static_cast<UINT32>(std::wcslen(label)), fmtButton_.Get(), textRect, brush_.Get());
    }
}

void SettingsWindow::DrawDropdown(ControlId id, const wchar_t* valueText) noexcept
{
    const D2D1_RECT_F& r = controlRects_[static_cast<std::size_t>(id)];
    const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(r, kControlRadius, kControlRadius);

    const bool isOpen = (openDropdown_ == id);
    D2D1_COLOR_F bg = theme_.controlBg;
    if (pressed_ == id || isOpen)
    {
        bg = theme_.controlPressedBg;
    }
    else if (hovered_ == id)
    {
        bg = theme_.controlHoverBg;
    }

    brush_->SetColor(bg);
    rt_->FillRoundedRectangle(rr, brush_.Get());
    brush_->SetColor(theme_.controlBorder);
    rt_->DrawRoundedRectangle(rr, brush_.Get(), 1.0f);

    if (focused_ == id || isOpen)
    {
        brush_->SetColor(theme_.accent);
        rt_->DrawRoundedRectangle(rr, brush_.Get(), 1.6f);
    }

    brush_->SetColor(theme_.textPrimary);
    if (fmtBody_)
    {
        const D2D1_RECT_F textRect = {r.left + 10.0f, r.top, r.right - 26.0f, r.bottom};
        rt_->DrawTextW(valueText, static_cast<UINT32>(std::wcslen(valueText)), fmtBody_.Get(), textRect,
                       brush_.Get());
    }

    // Crisp vector chevron (flips upward while dropdown menu is open).
    const float cx = r.right - 14.0f;
    const float cy = (r.top + r.bottom) * 0.5f;
    brush_->SetColor(theme_.textSecondary);
    if (isOpen)
    {
        rt_->DrawLine(D2D1::Point2F(cx - 4.0f, cy + 2.0f), D2D1::Point2F(cx, cy - 2.5f), brush_.Get(), 1.4f);
        rt_->DrawLine(D2D1::Point2F(cx, cy - 2.5f), D2D1::Point2F(cx + 4.0f, cy + 2.0f), brush_.Get(), 1.4f);
    }
    else
    {
        rt_->DrawLine(D2D1::Point2F(cx - 4.0f, cy - 2.0f), D2D1::Point2F(cx, cy + 2.5f), brush_.Get(), 1.4f);
        rt_->DrawLine(D2D1::Point2F(cx, cy + 2.5f), D2D1::Point2F(cx + 4.0f, cy - 2.0f), brush_.Get(), 1.4f);
    }
}

void SettingsWindow::DrawCheckbox(ControlId id, const wchar_t* label, bool checked) noexcept
{
    const D2D1_RECT_F& r = controlRects_[static_cast<std::size_t>(id)];
    const float boxSize = 18.0f;
    const float boxTop = (r.top + r.bottom - boxSize) * 0.5f;
    const D2D1_RECT_F box = {r.left, boxTop, r.left + boxSize, boxTop + boxSize};
    const D2D1_ROUNDED_RECT boxRr = D2D1::RoundedRect(box, 4.0f, 4.0f);

    if (hovered_ == id)
    {
        D2D1_COLOR_F hoverRow = theme_.controlHoverBg;
        hoverRow.a = 0.35f;
        brush_->SetColor(hoverRow);
        const D2D1_RECT_F rowBg = {r.left - 6.0f, r.top, r.right + 6.0f, r.bottom};
        rt_->FillRoundedRectangle(D2D1::RoundedRect(rowBg, 4.0f, 4.0f), brush_.Get());
    }

    if (checked)
    {
        brush_->SetColor((hovered_ == id) ? theme_.accentHover : theme_.accent);
        rt_->FillRoundedRectangle(boxRr, brush_.Get());
        // Vector checkmark
        brush_->SetColor(theme_.accentText);
        rt_->DrawLine(D2D1::Point2F(box.left + 4.2f, box.top + 9.2f),
                      D2D1::Point2F(box.left + 7.6f, box.top + 12.8f), brush_.Get(), 1.8f);
        rt_->DrawLine(D2D1::Point2F(box.left + 7.6f, box.top + 12.8f),
                      D2D1::Point2F(box.left + 13.8f, box.top + 5.6f), brush_.Get(), 1.8f);
    }
    else
    {
        brush_->SetColor(theme_.controlBg);
        rt_->FillRoundedRectangle(boxRr, brush_.Get());
        brush_->SetColor((hovered_ == id) ? theme_.textPrimary : theme_.controlBorder);
        rt_->DrawRoundedRectangle(boxRr, brush_.Get(), 1.2f);
    }

    if (focused_ == id)
    {
        brush_->SetColor(theme_.accent);
        const D2D1_RECT_F focusBox = {box.left - 2.0f, box.top - 2.0f, box.right + 2.0f, box.bottom + 2.0f};
        rt_->DrawRoundedRectangle(D2D1::RoundedRect(focusBox, 5.0f, 5.0f), brush_.Get(), 1.4f);
    }

    brush_->SetColor(theme_.textPrimary);
    if (fmtBody_)
    {
        const D2D1_RECT_F labelRect = {box.right + 10.0f, r.top, r.right, r.bottom};
        rt_->DrawTextW(label, static_cast<UINT32>(std::wcslen(label)), fmtBody_.Get(), labelRect, brush_.Get());
    }
}

void SettingsWindow::DrawFooterLink(ControlId id, const wchar_t* label) noexcept
{
    const D2D1_RECT_F& r = controlRects_[static_cast<std::size_t>(id)];
    brush_->SetColor((hovered_ == id || focused_ == id) ? theme_.accent : theme_.textSecondary);
    if (fmtSmall_)
    {
        (void)fmtSmall_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        rt_->DrawTextW(label, static_cast<UINT32>(std::wcslen(label)), fmtSmall_.Get(), r, brush_.Get());
        (void)fmtSmall_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    }
    if (hovered_ == id || focused_ == id)
    {
        rt_->DrawLine(D2D1::Point2F(r.left + 10.0f, r.bottom - 2.0f),
                      D2D1::Point2F(r.right - 10.0f, r.bottom - 2.0f), brush_.Get(), 1.0f);
    }
}

void SettingsWindow::Paint() noexcept
{
    using i18n::StringId;
    if (!EnsureRenderTarget())
    {
        return;
    }
    if (thumbDirty_)
    {
        RebuildThumbBitmap();
    }

    const i18n::Language lang = state_.config.language;
    const bool isPt = (i18n::ResolveLanguage(lang) == i18n::Language::PtBr);

    rt_->BeginDraw();
    if (micaActive_)
    {
        // Transparent clear lets Windows 11 DWM Mica shine cleanly behind the cards.
        rt_->Clear(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.0f));
    }
    else
    {
        rt_->Clear(theme_.windowBg);
    }

    // 1) Header: App icon + Title + Version pill + Live status line
    if (appIconBitmap_)
    {
        const D2D1_RECT_F iconRect = {kMargin, 18.0f, kMargin + 40.0f, 58.0f};
        rt_->DrawBitmap(appIconBitmap_.Get(), iconRect, 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    }

    brush_->SetColor(theme_.textPrimary);
    if (fmtTitle_)
    {
        const wchar_t* title = i18n::Tr(lang, StringId::AppTitle);
        rt_->DrawTextW(title, static_cast<UINT32>(std::wcslen(title)), fmtTitle_.Get(),
                       D2D1::RectF(kMargin + 50.0f, 16.0f, 180.0f, 44.0f), brush_.Get());
    }

    // Version pill ("v1.0.0")
    const D2D1_RECT_F pillRect = {148.0f, 21.0f, 196.0f, 39.0f};
    brush_->SetColor(theme_.pillBg);
    rt_->FillRoundedRectangle(D2D1::RoundedRect(pillRect, 9.0f, 9.0f), brush_.Get());
    brush_->SetColor(theme_.textSecondary);
    if (fmtSection_)
    {
        const wchar_t* ver = L"v" IPOTYVA_VERSION_STRING_W;
        (void)fmtSection_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        rt_->DrawTextW(ver, static_cast<UINT32>(std::wcslen(ver)), fmtSection_.Get(), pillRect, brush_.Get());
        (void)fmtSection_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    }

    // Live status dot + text
    D2D1_COLOR_F dotColor = theme_.textSecondary;
    wchar_t statusText[160]{};
    wchar_t monSuffix[48]{};
    if (state_.monitorCount == 1)
    {
        (void)::StringCchCopyW(monSuffix, ARRAYSIZE(monSuffix), i18n::Tr(lang, StringId::MonitorsSingular));
    }
    else
    {
        (void)::StringCchPrintfW(monSuffix, ARRAYSIZE(monSuffix), L"%zu %s", state_.monitorCount,
                                 i18n::Tr(lang, StringId::MonitorsPlural));
    }

    switch (state_.playbackState)
    {
    case TrayState::Active:
        dotColor = theme_.statusActive;
        (void)::StringCchPrintfW(statusText, ARRAYSIZE(statusText), L"%s \x00B7 %s",
                                 i18n::Tr(lang, StringId::StatusPlaying), monSuffix);
        break;
    case TrayState::Paused:
        dotColor = theme_.statusPaused;
        if (state_.pauseReason != policy::PauseReason::None)
        {
            (void)::StringCchPrintfW(statusText, ARRAYSIZE(statusText), L"%s (%s) \x00B7 %s",
                                     i18n::Tr(lang, StringId::StatusPaused),
                                     i18n::PauseReasonLabel(lang, state_.pauseReason), monSuffix);
        }
        else
        {
            (void)::StringCchPrintfW(statusText, ARRAYSIZE(statusText), L"%s \x00B7 %s",
                                     i18n::Tr(lang, StringId::StatusPaused), monSuffix);
        }
        break;
    case TrayState::Error:
        dotColor = theme_.statusError;
        (void)::StringCchCopyW(statusText, ARRAYSIZE(statusText), i18n::Tr(lang, StringId::StatusError));
        break;
    case TrayState::Idle:
    default:
        dotColor = theme_.textSecondary;
        (void)::StringCchPrintfW(statusText, ARRAYSIZE(statusText), L"%s \x00B7 %s",
                                 i18n::Tr(lang, StringId::StatusNoVideo), monSuffix);
        break;
    }

    brush_->SetColor(dotColor);
    rt_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(kMargin + 54.0f, 52.0f), 4.0f, 4.0f), brush_.Get());
    brush_->SetColor(theme_.textSecondary);
    if (fmtSmall_)
    {
        rt_->DrawTextW(statusText, static_cast<UINT32>(std::wcslen(statusText)), fmtSmall_.Get(),
                       D2D1::RectF(kMargin + 64.0f, 42.0f, kClientWidthDip - kMargin, 62.0f), brush_.Get());
    }

    // 2) Card 1 — CURRENT VIDEO
    auto drawSectionLabel = [&](float y, StringId id) {
        brush_->SetColor(theme_.textSecondary);
        if (fmtSection_)
        {
            const wchar_t* s = i18n::Tr(lang, id);
            rt_->DrawTextW(s, static_cast<UINT32>(std::wcslen(s)), fmtSection_.Get(),
                           D2D1::RectF(kMargin, y, kClientWidthDip - kMargin, y + 18.0f), brush_.Get());
        }
    };

    drawSectionLabel(kCard1Top - 22.0f, StringId::SectionCurrentVideo);
    DrawCard({kMargin, kCard1Top, kClientWidthDip - kMargin, kCard1Bottom});

    // 16:9 Rounded Thumbnail
    const D2D1_ROUNDED_RECT thumbRr = D2D1::RoundedRect(kThumbRect, 6.0f, 6.0f);
    brush_->SetColor(theme_.thumbPlaceholder);
    rt_->FillRoundedRectangle(thumbRr, brush_.Get());
    if (thumbBitmap_)
    {
        Microsoft::WRL::ComPtr<ID2D1BitmapBrush> bmpBrush;
        if (SUCCEEDED(rt_->CreateBitmapBrush(thumbBitmap_.Get(), &bmpBrush)))
        {
            const D2D1_SIZE_F bmpSize = thumbBitmap_->GetSize();
            const float dstW = kThumbRect.right - kThumbRect.left;
            const float dstH = kThumbRect.bottom - kThumbRect.top;
            const float scale = (std::max)(dstW / bmpSize.width, dstH / bmpSize.height);
            const float drawW = bmpSize.width * scale;
            const float drawH = bmpSize.height * scale;
            const float ox = kThumbRect.left + (dstW - drawW) * 0.5f;
            const float oy = kThumbRect.top + (dstH - drawH) * 0.5f;
            bmpBrush->SetTransform(D2D1::Matrix3x2F::Scale(scale, scale) * D2D1::Matrix3x2F::Translation(ox, oy));
            bmpBrush->SetInterpolationMode(D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
            rt_->FillRoundedRectangle(thumbRr, bmpBrush.Get());
        }
    }
    else if (appIconBitmap_)
    {
        const float cx = (kThumbRect.left + kThumbRect.right) * 0.5f;
        const float cy = (kThumbRect.top + kThumbRect.bottom) * 0.5f;
        rt_->DrawBitmap(appIconBitmap_.Get(), D2D1::RectF(cx - 20.0f, cy - 20.0f, cx + 20.0f, cy + 20.0f),
                        0.32f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    }
    brush_->SetColor(theme_.cardBorder);
    rt_->DrawRoundedRectangle(thumbRr, brush_.Get(), 1.0f);

    // Video filename + metadata (top-aligned with generous vertical breathing room and strict clipping).
    const bool hasVideo = !state_.config.videoPath.empty();
    const float infoLeft = kThumbRect.right + 16.0f;
    const float infoRight = kClientWidthDip - kMargin - 14.0f;
    const float titleTop = hasVideo ? (kCard1Top + 18.0f) : (kCard1Top + 14.0f);
    const float subTop = hasVideo ? (kCard1Top + 45.0f) : (kCard1Top + 39.0f);
    const float subBottom = hasVideo ? (kCard1Top + 65.0f) : (kCard1Top + 74.0f);

    brush_->SetColor(theme_.textPrimary);
    if (fmtCardTitle_)
    {
        const wchar_t* nameText = hasVideo ? state_.videoMeta.fileName.c_str()
                                           : i18n::Tr(lang, StringId::NoVideoTitle);
        rt_->DrawTextW(nameText, static_cast<UINT32>(std::wcslen(nameText)), fmtCardTitle_.Get(),
                       D2D1::RectF(infoLeft, titleTop, infoRight, titleTop + 21.0f), brush_.Get(),
                       D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }
    brush_->SetColor(theme_.textSecondary);
    IDWriteTextFormat* subFmt = hasVideo ? fmtSmallSingle_.Get() : fmtSmallWrap_.Get();
    if (subFmt)
    {
        const std::wstring metaStr = hasVideo ? FormatVideoMetadataLine(state_.videoMeta, isPt)
                                              : std::wstring(i18n::Tr(lang, StringId::NoVideoSubtitle));
        rt_->DrawTextW(metaStr.c_str(), static_cast<UINT32>(metaStr.size()), subFmt,
                       D2D1::RectF(infoLeft, subTop, infoRight, subBottom), brush_.Get(),
                       D2D1_DRAW_TEXT_OPTIONS_CLIP);
    }

    DrawButton(ControlId::ChooseVideo, i18n::Tr(lang, StringId::BtnChooseVideo), /*primary=*/true, true);
    const bool isUserPaused = (state_.pauseReason == policy::PauseReason::Manual);
    DrawButton(ControlId::PauseResume,
               i18n::Tr(lang, isUserPaused ? StringId::BtnResume : StringId::BtnPause), false, hasVideo);
    DrawButton(ControlId::RemoveVideo, i18n::Tr(lang, StringId::BtnRemove), false, hasVideo);

    // 3) Card 2 — DISPLAY
    drawSectionLabel(kCard2Top - 22.0f, StringId::SectionDisplay);
    DrawCard({kMargin, kCard2Top, kClientWidthDip - kMargin, kCard2Bottom});
    brush_->SetColor(theme_.textPrimary);
    if (fmtBody_)
    {
        const wchar_t* lbl = i18n::Tr(lang, StringId::LabelScaleMode);
        rt_->DrawTextW(lbl, static_cast<UINT32>(std::wcslen(lbl)), fmtBody_.Get(),
                       D2D1::RectF(kMargin + 14.0f, kCard2Top + 14.0f, kClientWidthDip - 246.0f,
                                   kCard2Top + 44.0f),
                       brush_.Get());
    }
    StringId scaleId = StringId::ScaleFill;
    switch (state_.config.scaleMode)
    {
    case render::ScaleMode::Fit:
        scaleId = StringId::ScaleFit;
        break;
    case render::ScaleMode::Stretch:
        scaleId = StringId::ScaleStretch;
        break;
    case render::ScaleMode::Center:
        scaleId = StringId::ScaleCenter;
        break;
    case render::ScaleMode::Fill:
    default:
        scaleId = StringId::ScaleFill;
        break;
    }
    DrawDropdown(ControlId::ScaleDropdown, i18n::Tr(lang, scaleId));

    wchar_t monLine[128]{};
    if (state_.monitorCount <= 1)
    {
        if (state_.primaryMonitorWidth > 0 && state_.primaryMonitorHeight > 0)
        {
            (void)::StringCchPrintfW(monLine, ARRAYSIZE(monLine), L"%s \x00B7 %ld\x00D7%ld",
                                     i18n::Tr(lang, StringId::MonitorsLoopSingle),
                                     state_.primaryMonitorWidth, state_.primaryMonitorHeight);
        }
        else
        {
            (void)::StringCchCopyW(monLine, ARRAYSIZE(monLine), i18n::Tr(lang, StringId::MonitorsLoopSingle));
        }
    }
    else
    {
        (void)::StringCchPrintfW(monLine, ARRAYSIZE(monLine), i18n::Tr(lang, StringId::MonitorsLoopMulti),
                                 state_.monitorCount);
    }
    brush_->SetColor(theme_.textSecondary);
    if (fmtSmall_)
    {
        rt_->DrawTextW(monLine, static_cast<UINT32>(std::wcslen(monLine)), fmtSmall_.Get(),
                       D2D1::RectF(kMargin + 14.0f, kCard2Top + 52.0f, kClientWidthDip - kMargin - 14.0f,
                                   kCard2Bottom - 10.0f),
                       brush_.Get());
    }

    // 4) Card 3 — POWER & AUTO-PAUSE
    drawSectionLabel(kCard3Top - 22.0f, StringId::SectionPower);
    DrawCard({kMargin, kCard3Top, kClientWidthDip - kMargin, kCard3Bottom});
    DrawCheckbox(ControlId::CheckFullscreen, i18n::Tr(lang, StringId::CheckPauseFullscreen),
                 state_.config.policy.pauseOnFullscreen);
    DrawCheckbox(ControlId::CheckMaximized, i18n::Tr(lang, StringId::CheckPauseMaximized),
                 state_.config.policy.pauseOnMaximized);
    DrawCheckbox(ControlId::CheckBattery, i18n::Tr(lang, StringId::CheckPauseBattery),
                 state_.config.policy.pauseOnBattery);
    DrawCheckbox(ControlId::CheckRdp, i18n::Tr(lang, StringId::CheckPauseRdp),
                 state_.config.policy.pauseOnRemoteSession);

    brush_->SetColor(theme_.textSecondary);
    if (fmtSmall_)
    {
        const wchar_t* note = i18n::Tr(lang, StringId::NoteAlwaysPause);
        rt_->DrawTextW(note, static_cast<UINT32>(std::wcslen(note)), fmtSmall_.Get(),
                       D2D1::RectF(kMargin + 14.0f, kCard3Top + 132.0f, kClientWidthDip - kMargin - 14.0f,
                                   kCard3Bottom - 6.0f),
                       brush_.Get());
    }

    // 5) Card 4 — SYSTEM
    drawSectionLabel(kCard4Top - 22.0f, StringId::SectionSystem);
    DrawCard({kMargin, kCard4Top, kClientWidthDip - kMargin, kCard4Bottom});
    DrawCheckbox(ControlId::CheckAutostart, i18n::Tr(lang, StringId::CheckAutostart),
                 state_.autostartEnabled);

    brush_->SetColor(theme_.textPrimary);
    if (fmtBody_)
    {
        const wchar_t* lbl = i18n::Tr(lang, StringId::LabelLanguage);
        rt_->DrawTextW(lbl, static_cast<UINT32>(std::wcslen(lbl)), fmtBody_.Get(),
                       D2D1::RectF(kMargin + 14.0f, kCard4Top + 44.0f, kClientWidthDip - 246.0f,
                                   kCard4Top + 72.0f),
                       brush_.Get());
    }
    StringId langLabelId = StringId::LangAuto;
    if (state_.config.language == i18n::Language::PtBr)
    {
        langLabelId = StringId::LangPtBr;
    }
    else if (state_.config.language == i18n::Language::EnUs)
    {
        langLabelId = StringId::LangEnUs;
    }
    DrawDropdown(ControlId::LanguageDropdown, i18n::Tr(lang, langLabelId));

    // 6) Footer links
    DrawFooterLink(ControlId::LinkDataFolder, i18n::Tr(lang, StringId::LinkOpenLogs));
    DrawFooterLink(ControlId::LinkRestoreWallpaper, i18n::Tr(lang, StringId::LinkRestoreWallpaper));
    DrawFooterLink(ControlId::LinkAbout, i18n::Tr(lang, StringId::LinkAbout));

    brush_->SetColor(theme_.textSecondary);
    if (fmtSmall_)
    {
        (void)fmtSmall_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        rt_->DrawTextW(L"\x00B7", 1, fmtSmall_.Get(), D2D1::RectF(196.0f, kFooterTop, 206.0f, kFooterTop + 22.0f),
                       brush_.Get());
        rt_->DrawTextW(L"\x00B7", 1, fmtSmall_.Get(), D2D1::RectF(346.0f, kFooterTop, 356.0f, kFooterTop + 22.0f),
                       brush_.Get());
        (void)fmtSmall_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    }

    const HRESULT hr = rt_->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET)
    {
        DiscardRenderTarget();
        ::InvalidateRect(hwnd_.Get(), nullptr, FALSE);
    }
}

SettingsWindow::ControlId SettingsWindow::HitTest(float dipX, float dipY) const noexcept
{
    for (std::size_t i = 0; i < controlRects_.size(); ++i)
    {
        const auto id = static_cast<ControlId>(i);
        if (IsControlEnabled(id) && PointInRect(controlRects_[i], dipX, dipY))
        {
            return id;
        }
    }
    return ControlId::None;
}

bool SettingsWindow::IsControlEnabled(ControlId id) const noexcept
{
    if (id == ControlId::PauseResume || id == ControlId::RemoveVideo)
    {
        return !state_.config.videoPath.empty();
    }
    return true;
}

void SettingsWindow::ActivateControl(ControlId id) noexcept
{
    switch (id)
    {
    case ControlId::ChooseVideo:
        if (callbacks_.onChooseVideo)
        {
            callbacks_.onChooseVideo(callbacks_.context);
        }
        break;
    case ControlId::PauseResume:
        if (callbacks_.onTogglePause)
        {
            callbacks_.onTogglePause(callbacks_.context);
        }
        break;
    case ControlId::RemoveVideo:
        if (callbacks_.onRemoveVideo)
        {
            callbacks_.onRemoveVideo(callbacks_.context);
        }
        break;
    case ControlId::ScaleDropdown:
        ShowScaleMenu();
        break;
    case ControlId::CheckFullscreen:
        if (callbacks_.onPolicyChanged)
        {
            policy::PolicyConfig next = state_.config.policy;
            next.pauseOnFullscreen = !next.pauseOnFullscreen;
            callbacks_.onPolicyChanged(callbacks_.context, next);
        }
        break;
    case ControlId::CheckMaximized:
        if (callbacks_.onPolicyChanged)
        {
            policy::PolicyConfig next = state_.config.policy;
            next.pauseOnMaximized = !next.pauseOnMaximized;
            callbacks_.onPolicyChanged(callbacks_.context, next);
        }
        break;
    case ControlId::CheckBattery:
        if (callbacks_.onPolicyChanged)
        {
            policy::PolicyConfig next = state_.config.policy;
            next.pauseOnBattery = !next.pauseOnBattery;
            callbacks_.onPolicyChanged(callbacks_.context, next);
        }
        break;
    case ControlId::CheckRdp:
        if (callbacks_.onPolicyChanged)
        {
            policy::PolicyConfig next = state_.config.policy;
            next.pauseOnRemoteSession = !next.pauseOnRemoteSession;
            callbacks_.onPolicyChanged(callbacks_.context, next);
        }
        break;
    case ControlId::CheckAutostart:
        if (callbacks_.onAutostartChanged)
        {
            callbacks_.onAutostartChanged(callbacks_.context, !state_.autostartEnabled);
        }
        break;
    case ControlId::LanguageDropdown:
        ShowLanguageMenu();
        break;
    case ControlId::LinkDataFolder:
        if (callbacks_.onOpenDataFolder)
        {
            callbacks_.onOpenDataFolder(callbacks_.context);
        }
        break;
    case ControlId::LinkRestoreWallpaper:
        if (callbacks_.onRestoreWallpaper)
        {
            callbacks_.onRestoreWallpaper(callbacks_.context);
        }
        break;
    case ControlId::LinkAbout:
        ShowAboutDialog();
        break;
    default:
        break;
    }
}

UINT SettingsWindow::TrackDropdownMenu(ControlId id, HMENU menu) noexcept
{
    if (!menu || !hwnd_)
    {
        return 0;
    }

    const D2D1_RECT_F& r = controlRects_[static_cast<std::size_t>(id)];
    POINT pt{::MulDiv(static_cast<int>(r.left), static_cast<int>(dpi_), 96),
             ::MulDiv(static_cast<int>(r.bottom + 2.0f), static_cast<int>(dpi_), 96)};
    ::ClientToScreen(hwnd_.Get(), &pt);

    openDropdown_ = id;
    suppressDropdownClick_ = ControlId::None;
    ::InvalidateRect(hwnd_.Get(), nullptr, FALSE);
    ::UpdateWindow(hwnd_.Get());

    const UINT chosen = static_cast<UINT>(
        ::TrackPopupMenuEx(menu, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y,
                           hwnd_.Get(), nullptr));

    openDropdown_ = ControlId::None;

    if (chosen == 0)
    {
        // When the user clicks the dropdown header itself to close an open popup menu,
        // user32 exits TrackPopupMenuEx while leaving WM_LBUTTONDOWN in our message queue.
        // Consume that click so the dropdown closes cleanly without flickering or reopening.
        bool consumedQueued = false;
        MSG queued{};
        if (::PeekMessageW(&queued, hwnd_.Get(), WM_LBUTTONDOWN, WM_LBUTTONDOWN, PM_NOREMOVE))
        {
            const float qx =
                static_cast<float>(static_cast<short>(LOWORD(queued.lParam))) * 96.0f / static_cast<float>(dpi_);
            const float qy =
                static_cast<float>(static_cast<short>(HIWORD(queued.lParam))) * 96.0f / static_cast<float>(dpi_);
            if (HitTest(qx, qy) == id)
            {
                (void)::PeekMessageW(&queued, hwnd_.Get(), WM_LBUTTONDOWN, WM_LBUTTONDOWN, PM_REMOVE);
                consumedQueued = true;
            }
        }
        if (!consumedQueued)
        {
            POINT cur{};
            if (::GetCursorPos(&cur) && ::ScreenToClient(hwnd_.Get(), &cur))
            {
                const float cx = static_cast<float>(cur.x) * 96.0f / static_cast<float>(dpi_);
                const float cy = static_cast<float>(cur.y) * 96.0f / static_cast<float>(dpi_);
                if ((::GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0 && HitTest(cx, cy) == id)
                {
                    suppressDropdownClick_ = id;
                    suppressDropdownUntilTick_ = ::GetTickCount64() + 300;
                }
            }
        }
    }

    ::InvalidateRect(hwnd_.Get(), nullptr, FALSE);
    return chosen;
}

void SettingsWindow::ShowScaleMenu() noexcept
{
    using i18n::StringId;
    UniqueMenu menu{::CreatePopupMenu()};
    if (!menu || !hwnd_)
    {
        return;
    }

    const i18n::Language lang = state_.config.language;
    const auto addItem = [&](UINT id, StringId text, render::ScaleMode m) {
        const UINT flags = MF_STRING | ((state_.config.scaleMode == m) ? MF_CHECKED : 0u);
        (void)::AppendMenuW(menu.Get(), flags, id, i18n::Tr(lang, text));
    };
    addItem(1, StringId::ScaleFill, render::ScaleMode::Fill);
    addItem(2, StringId::ScaleFit, render::ScaleMode::Fit);
    addItem(3, StringId::ScaleStretch, render::ScaleMode::Stretch);
    addItem(4, StringId::ScaleCenter, render::ScaleMode::Center);

    const UINT chosen = TrackDropdownMenu(ControlId::ScaleDropdown, menu.Get());
    if (chosen >= 1 && chosen <= 4 && callbacks_.onScaleModeChanged)
    {
        constexpr render::ScaleMode kModes[] = {render::ScaleMode::Fill, render::ScaleMode::Fit,
                                                render::ScaleMode::Stretch, render::ScaleMode::Center};
        callbacks_.onScaleModeChanged(callbacks_.context, kModes[chosen - 1]);
    }
}

void SettingsWindow::ShowLanguageMenu() noexcept
{
    using i18n::StringId;
    UniqueMenu menu{::CreatePopupMenu()};
    if (!menu || !hwnd_)
    {
        return;
    }

    const i18n::Language lang = state_.config.language;
    const auto addItem = [&](UINT id, StringId text, i18n::Language l) {
        const UINT flags = MF_STRING | ((state_.config.language == l) ? MF_CHECKED : 0u);
        (void)::AppendMenuW(menu.Get(), flags, id, i18n::Tr(lang, text));
    };
    addItem(1, StringId::LangAuto, i18n::Language::Auto);
    addItem(2, StringId::LangPtBr, i18n::Language::PtBr);
    addItem(3, StringId::LangEnUs, i18n::Language::EnUs);

    const UINT chosen = TrackDropdownMenu(ControlId::LanguageDropdown, menu.Get());
    if (chosen >= 1 && chosen <= 3 && callbacks_.onLanguageChanged)
    {
        constexpr i18n::Language kLangs[] = {i18n::Language::Auto, i18n::Language::PtBr, i18n::Language::EnUs};
        callbacks_.onLanguageChanged(callbacks_.context, kLangs[chosen - 1]);
    }
}

void SettingsWindow::ShowAboutDialog() noexcept
{
    using i18n::StringId;
    wchar_t body[512]{};
    (void)::StringCchPrintfW(body, ARRAYSIZE(body), i18n::Tr(state_.config.language, StringId::AboutBody),
                             L"v" IPOTYVA_VERSION_STRING_W);
    (void)::MessageBoxW(hwnd_.Get(), body, i18n::Tr(state_.config.language, StringId::AboutTitle),
                        MB_OK | MB_ICONINFORMATION);
}

void SettingsWindow::MoveFocus(int delta) noexcept
{
    constexpr int kCount = static_cast<int>(ControlId::Count);
    int cur = static_cast<int>(focused_);
    for (int step = 0; step < kCount; ++step)
    {
        cur = (cur < 0) ? (delta > 0 ? 0 : kCount - 1) : ((cur + delta + kCount) % kCount);
        const auto next = static_cast<ControlId>(cur);
        if (IsControlEnabled(next))
        {
            focused_ = next;
            ::InvalidateRect(hwnd_.Get(), nullptr, FALSE);
            return;
        }
    }
}

void SettingsWindow::ResizeWindowForDpi(UINT newDpi, const RECT* suggestedRect) noexcept
{
    dpi_ = (newDpi > 0) ? newDpi : 96;
    if (!hwnd_)
    {
        return;
    }

    if (suggestedRect)
    {
        ::SetWindowPos(hwnd_.Get(), nullptr, suggestedRect->left, suggestedRect->top,
                       suggestedRect->right - suggestedRect->left, suggestedRect->bottom - suggestedRect->top,
                       SWP_NOZORDER | SWP_NOACTIVATE);
    }

    if (rt_)
    {
        rt_->SetDpi(static_cast<float>(dpi_), static_cast<float>(dpi_));
        RECT rc{};
        if (::GetClientRect(hwnd_.Get(), &rc))
        {
            (void)rt_->Resize(D2D1::SizeU(static_cast<UINT>((std::max)(1L, rc.right - rc.left)),
                                          static_cast<UINT>((std::max)(1L, rc.bottom - rc.top))));
        }
    }
    ::InvalidateRect(hwnd_.Get(), nullptr, FALSE);
}

LRESULT CALLBACK SettingsWindow::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) noexcept
{
    SettingsWindow* self = nullptr;
    if (msg == WM_NCCREATE)
    {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        self = static_cast<SettingsWindow*>(cs->lpCreateParams);
        ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->hwnd_.Reset(hwnd);
    }
    else
    {
        self = reinterpret_cast<SettingsWindow*>(::GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self)
    {
        return self->HandleMessage(hwnd, msg, wParam, lParam);
    }
    return ::DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT SettingsWindow::HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) noexcept
{
    switch (msg)
    {
    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT:
    {
        PAINTSTRUCT ps{};
        (void)::BeginPaint(hwnd, &ps);
        Paint();
        ::EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_SIZE:
        if (rt_ && wParam != SIZE_MINIMIZED)
        {
            const UINT w = (std::max)(1u, static_cast<UINT>(LOWORD(lParam)));
            const UINT h = (std::max)(1u, static_cast<UINT>(HIWORD(lParam)));
            (void)rt_->Resize(D2D1::SizeU(w, h));
            ::InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;

    case WM_DPICHANGED:
        ResizeWindowForDpi(HIWORD(wParam), reinterpret_cast<const RECT*>(lParam));
        return 0;

    case WM_MOUSEMOVE:
    {
        if (!trackingMouse_)
        {
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
            if (::TrackMouseEvent(&tme))
            {
                trackingMouse_ = true;
            }
        }
        const float dipX = static_cast<float>(static_cast<short>(LOWORD(lParam))) * 96.0f / static_cast<float>(dpi_);
        const float dipY = static_cast<float>(static_cast<short>(HIWORD(lParam))) * 96.0f / static_cast<float>(dpi_);
        const ControlId hit = HitTest(dipX, dipY);
        if (hit != hovered_)
        {
            hovered_ = hit;
            ::InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;
    }

    case WM_MOUSELEAVE:
        trackingMouse_ = false;
        if (hovered_ != ControlId::None || pressed_ != ControlId::None)
        {
            hovered_ = ControlId::None;
            pressed_ = ControlId::None;
            ::InvalidateRect(hwnd, nullptr, FALSE);
        }
        return 0;

    case WM_SETCURSOR:
        if (LOWORD(lParam) == HTCLIENT && hovered_ != ControlId::None)
        {
            ::SetCursor(::LoadCursorW(nullptr, IDC_HAND));
            return TRUE;
        }
        break;

    case WM_LBUTTONDOWN:
    {
        if (openDropdown_ != ControlId::None)
        {
            return 0;
        }
        const float dipX = static_cast<float>(static_cast<short>(LOWORD(lParam))) * 96.0f / static_cast<float>(dpi_);
        const float dipY = static_cast<float>(static_cast<short>(HIWORD(lParam))) * 96.0f / static_cast<float>(dpi_);
        const ControlId hit = HitTest(dipX, dipY);
        if (hit != ControlId::None && hit == suppressDropdownClick_ &&
            ::GetTickCount64() <= suppressDropdownUntilTick_)
        {
            suppressDropdownClick_ = ControlId::None;
            pressed_ = ControlId::None;
            ::InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        suppressDropdownClick_ = ControlId::None;
        pressed_ = hit;
        focused_ = hit;
        if (hit != ControlId::None)
        {
            ::SetCapture(hwnd);
        }
        ::InvalidateRect(hwnd, nullptr, FALSE);
        return 0;
    }

    case WM_LBUTTONUP:
    {
        const ControlId wasPressed = pressed_;
        pressed_ = ControlId::None;
        if (::GetCapture() == hwnd)
        {
            ::ReleaseCapture();
        }
        if (wasPressed == ControlId::None)
        {
            suppressDropdownClick_ = ControlId::None;
            return 0;
        }
        const float dipX = static_cast<float>(static_cast<short>(LOWORD(lParam))) * 96.0f / static_cast<float>(dpi_);
        const float dipY = static_cast<float>(static_cast<short>(HIWORD(lParam))) * 96.0f / static_cast<float>(dpi_);
        const ControlId hit = HitTest(dipX, dipY);
        ::InvalidateRect(hwnd, nullptr, FALSE);
        if (hit == wasPressed)
        {
            ActivateControl(hit);
        }
        return 0;
    }

    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE)
        {
            Hide();
            return 0;
        }
        if (wParam == VK_TAB)
        {
            const bool shift = (::GetKeyState(VK_SHIFT) & 0x8000) != 0;
            MoveFocus(shift ? -1 : 1);
            return 0;
        }
        if ((wParam == VK_SPACE || wParam == VK_RETURN) && focused_ != ControlId::None &&
            IsControlEnabled(focused_))
        {
            ActivateControl(focused_);
            return 0;
        }
        break;

    case WM_CLOSE:
        // Closing Settings hides the window while keeping Ipotyva running quietly in the tray.
        Hide();
        return 0;

    case WM_NCDESTROY:
        DiscardRenderTarget();
        (void)hwnd_.Release();
        ::SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        break;

    default:
        break;
    }
    return ::DefWindowProcW(hwnd, msg, wParam, lParam);
}

} // namespace ipotyva::ui
