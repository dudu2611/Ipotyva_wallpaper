// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#include "ui/Theme.h"

#include <dwmapi.h>

#include <algorithm>
#include <cmath>

namespace ipotyva::ui
{
namespace
{

constexpr DWORD kDwmwaUseImmersiveDarkModeOld = 19; // Win10 1903/1909
constexpr DWORD kDwmwaUseImmersiveDarkMode = 20;    // Win10 2004+ / Win11
constexpr DWORD kDwmwaWindowCornerPreference = 33;  // Win11
constexpr DWORD kDwmwaSystemBackdropType = 38;      // Win11 22H2+ (build 22621+)
constexpr DWORD kDwmsbtMainWindow = 2;              // Mica
constexpr DWORD kDwmsbtNone = 1;
constexpr DWORD kDwmwcpDefault = 0;

bool ReadHkcuDword(const wchar_t* subkey, const wchar_t* valueName, DWORD& out) noexcept
{
    DWORD size = sizeof(DWORD);
    const LONG status = ::RegGetValueW(HKEY_CURRENT_USER, subkey, valueName, RRF_RT_REG_DWORD, nullptr, &out, &size);
    return status == ERROR_SUCCESS;
}

D2D1_COLOR_F HexColor(std::uint32_t rgb, float alpha = 1.0f) noexcept
{
    return D2D1::ColorF(static_cast<float>((rgb >> 16) & 0xFF) / 255.0f,
                        static_cast<float>((rgb >> 8) & 0xFF) / 255.0f,
                        static_cast<float>(rgb & 0xFF) / 255.0f, alpha);
}

D2D1_COLOR_F AdjustLuminance(D2D1_COLOR_F c, float delta) noexcept
{
    return D2D1::ColorF(std::clamp(c.r + delta, 0.0f, 1.0f), std::clamp(c.g + delta, 0.0f, 1.0f),
                        std::clamp(c.b + delta, 0.0f, 1.0f), c.a);
}

D2D1_COLOR_F ContrastingTextFor(D2D1_COLOR_F bg) noexcept
{
    // Perceived luminance (sRGB approximation) for legible text over arbitrary user accent colors.
    const float lum = 0.2126f * bg.r + 0.7152f * bg.g + 0.0722f * bg.b;
    return (lum > 0.52f) ? HexColor(0x141414) : HexColor(0xFFFFFF);
}

D2D1_COLOR_F QueryWindowsAccent(bool darkMode) noexcept
{
    DWORD abgr = 0;
    if (ReadHkcuDword(L"Software\\Microsoft\\Windows\\DWM", L"AccentColor", abgr))
    {
        const auto r = static_cast<float>(abgr & 0xFF) / 255.0f;
        const auto g = static_cast<float>((abgr >> 8) & 0xFF) / 255.0f;
        const auto b = static_cast<float>((abgr >> 16) & 0xFF) / 255.0f;
        // Ensure accent isn't too dark in dark mode or too washed out in light mode.
        const float lum = 0.2126f * r + 0.7152f * g + 0.0722f * b;
        if (darkMode && lum < 0.28f)
        {
            return AdjustLuminance(D2D1::ColorF(r, g, b, 1.0f), 0.25f);
        }
        if (!darkMode && lum > 0.72f)
        {
            return AdjustLuminance(D2D1::ColorF(r, g, b, 1.0f), -0.22f);
        }
        return D2D1::ColorF(r, g, b, 1.0f);
    }
    return darkMode ? HexColor(0x60CDFF) : HexColor(0x0067C0);
}

} // namespace

D2D1_COLOR_F ColorFromRef(COLORREF ref, float alpha) noexcept
{
    return D2D1::ColorF(static_cast<float>(GetRValue(ref)) / 255.0f,
                        static_cast<float>(GetGValue(ref)) / 255.0f,
                        static_cast<float>(GetBValue(ref)) / 255.0f, alpha);
}

ThemePalette QueryThemePalette() noexcept
{
    ThemePalette p{};

    HIGHCONTRASTW hc{};
    hc.cbSize = sizeof(hc);
    if (::SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(hc), &hc, 0))
    {
        p.highContrast = (hc.dwFlags & HCF_HIGHCONTRASTON) != 0;
    }

    constexpr wchar_t kPersonalizeKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize";
    DWORD appsLight = 1;
    if (ReadHkcuDword(kPersonalizeKey, L"AppsUseLightTheme", appsLight))
    {
        p.darkMode = (appsLight == 0);
    }
    DWORD sysLight = 0;
    if (ReadHkcuDword(kPersonalizeKey, L"SystemUsesLightTheme", sysLight))
    {
        p.darkTaskbar = (sysLight == 0);
    }

    if (p.highContrast)
    {
        const COLORREF winBg = ::GetSysColor(COLOR_WINDOW);
        const COLORREF winText = ::GetSysColor(COLOR_WINDOWTEXT);
        const COLORREF grayText = ::GetSysColor(COLOR_GRAYTEXT);
        const COLORREF highlight = ::GetSysColor(COLOR_HIGHLIGHT);
        const COLORREF highlightText = ::GetSysColor(COLOR_HIGHLIGHTTEXT);
        const COLORREF frame = ::GetSysColor(COLOR_WINDOWFRAME);

        p.windowBg = ColorFromRef(winBg);
        p.cardBg = ColorFromRef(winBg);
        p.cardBorder = ColorFromRef(frame);
        p.textPrimary = ColorFromRef(winText);
        p.textSecondary = ColorFromRef(grayText);
        p.accent = ColorFromRef(highlight);
        p.accentHover = ColorFromRef(highlight);
        p.accentPressed = ColorFromRef(highlight);
        p.accentText = ColorFromRef(highlightText);
        p.controlBg = ColorFromRef(winBg);
        p.controlHoverBg = ColorFromRef(highlight);
        p.controlPressedBg = ColorFromRef(highlight);
        p.controlBorder = ColorFromRef(winText);
        p.statusActive = ColorFromRef(highlight);
        p.statusPaused = ColorFromRef(grayText);
        p.statusError = ColorFromRef(highlight);
        p.pillBg = ColorFromRef(winBg);
        p.thumbPlaceholder = ColorFromRef(winBg);
        p.nativeBgRef = winBg;
        p.nativeCardRef = winBg;
        p.nativeTextRef = winText;
        return p;
    }

    p.accent = QueryWindowsAccent(p.darkMode);
    p.accentHover = AdjustLuminance(p.accent, p.darkMode ? 0.08f : -0.06f);
    p.accentPressed = AdjustLuminance(p.accent, p.darkMode ? -0.06f : -0.12f);
    p.accentText = ContrastingTextFor(p.accent);

    if (p.darkMode)
    {
        p.windowBg = HexColor(0x202020);
        p.cardBg = HexColor(0x2B2B2B, 0.80f);
        p.cardBorder = HexColor(0x3D3D3D, 0.90f);
        p.textPrimary = HexColor(0xFFFFFF);
        p.textSecondary = HexColor(0xA6A6A6);
        p.controlBg = HexColor(0x363636, 0.92f);
        p.controlHoverBg = HexColor(0x424242, 0.95f);
        p.controlPressedBg = HexColor(0x2D2D2D, 0.95f);
        p.controlBorder = HexColor(0x4F4F4F);
        p.statusActive = HexColor(0x3DC496); // Ipotyva Verde-Mata luminoso
        p.statusPaused = HexColor(0xFCE100);
        p.statusError = HexColor(0xFF99A4);
        p.pillBg = HexColor(0x383838, 0.85f);
        p.thumbPlaceholder = HexColor(0x161B22);
        p.nativeBgRef = RGB(32, 32, 32);
        p.nativeCardRef = RGB(43, 43, 43);
        p.nativeTextRef = RGB(255, 255, 255);
    }
    else
    {
        p.windowBg = HexColor(0xF3F3F3);
        p.cardBg = HexColor(0xFFFFFF, 0.86f);
        p.cardBorder = HexColor(0xE2E2E2, 0.95f);
        p.textPrimary = HexColor(0x1B1B1B);
        p.textSecondary = HexColor(0x5C5C5C);
        p.controlBg = HexColor(0xFBFBFB, 0.95f);
        p.controlHoverBg = HexColor(0xF0F0F0, 0.98f);
        p.controlPressedBg = HexColor(0xE5E5E5, 0.98f);
        p.controlBorder = HexColor(0xD2D2D2);
        p.statusActive = HexColor(0x1D755C); // Ipotyva Verde-Mata escuro
        p.statusPaused = HexColor(0x9D5D00);
        p.statusError = HexColor(0xC42B1C);
        p.pillBg = HexColor(0xE6E6E6, 0.90f);
        p.thumbPlaceholder = HexColor(0xE8ECEF);
        p.nativeBgRef = RGB(243, 243, 243);
        p.nativeCardRef = RGB(255, 255, 255);
        p.nativeTextRef = RGB(27, 27, 27);
    }

    return p;
}

void RefreshAppDarkModeSupport() noexcept
{
    // Best-effort undocumented uxtheme ordinals (Win10 1903+ / Win11) for native dark popup menus.
    // Strictly loaded from System32; silently skipped if unavailable in any future build.
    const HMODULE ux = ::LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!ux)
    {
        return;
    }

    using FnSetPreferredAppMode = int(WINAPI*)(int);
    using FnFlushMenuThemes = void(WINAPI*)();
    const auto setPreferred =
        reinterpret_cast<FnSetPreferredAppMode>(::GetProcAddress(ux, MAKEINTRESOURCEA(135)));
    const auto flushMenus = reinterpret_cast<FnFlushMenuThemes>(::GetProcAddress(ux, MAKEINTRESOURCEA(136)));

    if (setPreferred)
    {
        constexpr int kAllowDark = 1;
        (void)setPreferred(kAllowDark);
    }
    if (flushMenus)
    {
        flushMenus();
    }

    ::FreeLibrary(ux);
}

bool ApplyWindowBackdropAndFrame(HWND hwnd, const ThemePalette& palette) noexcept
{
    if (!hwnd || !::IsWindow(hwnd))
    {
        return false;
    }

    const BOOL dark = (!palette.highContrast && palette.darkMode) ? TRUE : FALSE;
    if (FAILED(::DwmSetWindowAttribute(hwnd, kDwmwaUseImmersiveDarkMode, &dark, sizeof(dark))))
    {
        (void)::DwmSetWindowAttribute(hwnd, kDwmwaUseImmersiveDarkModeOld, &dark, sizeof(dark));
    }

    const DWORD corners = kDwmwcpDefault;
    (void)::DwmSetWindowAttribute(hwnd, kDwmwaWindowCornerPreference, &corners, sizeof(corners));

    if (palette.highContrast)
    {
        const DWORD none = kDwmsbtNone;
        (void)::DwmSetWindowAttribute(hwnd, kDwmwaSystemBackdropType, &none, sizeof(none));
        const MARGINS zero{0, 0, 0, 0};
        (void)::DwmExtendFrameIntoClientArea(hwnd, &zero);
        return false;
    }

    const DWORD mica = kDwmsbtMainWindow;
    if (SUCCEEDED(::DwmSetWindowAttribute(hwnd, kDwmwaSystemBackdropType, &mica, sizeof(mica))))
    {
        const MARGINS full{-1, -1, -1, -1};
        if (SUCCEEDED(::DwmExtendFrameIntoClientArea(hwnd, &full)))
        {
            return true;
        }
    }

    const MARGINS zero{0, 0, 0, 0};
    (void)::DwmExtendFrameIntoClientArea(hwnd, &zero);
    return false;
}

} // namespace ipotyva::ui
