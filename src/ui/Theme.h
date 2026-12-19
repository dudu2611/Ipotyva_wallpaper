// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
//
// Native Windows 10/11 theme tokens (Light, Dark, High Contrast, Accent Color) and DWM Mica
// backdrop integration.
#pragma once

#include <windows.h>
#include <d2d1.h>

namespace ipotyva::ui
{

struct ThemePalette
{
    bool darkMode = false;
    bool darkTaskbar = true;
    bool highContrast = false;

    D2D1_COLOR_F windowBg{};
    D2D1_COLOR_F cardBg{};
    D2D1_COLOR_F cardBorder{};
    D2D1_COLOR_F textPrimary{};
    D2D1_COLOR_F textSecondary{};
    D2D1_COLOR_F accent{};
    D2D1_COLOR_F accentHover{};
    D2D1_COLOR_F accentPressed{};
    D2D1_COLOR_F accentText{};
    D2D1_COLOR_F controlBg{};
    D2D1_COLOR_F controlHoverBg{};
    D2D1_COLOR_F controlPressedBg{};
    D2D1_COLOR_F controlBorder{};
    D2D1_COLOR_F statusActive{};
    D2D1_COLOR_F statusPaused{};
    D2D1_COLOR_F statusError{};
    D2D1_COLOR_F pillBg{};
    D2D1_COLOR_F thumbPlaceholder{};

    COLORREF nativeBgRef = RGB(243, 243, 243);
    COLORREF nativeCardRef = RGB(255, 255, 255);
    COLORREF nativeTextRef = RGB(27, 27, 27);
};

[[nodiscard]] ThemePalette QueryThemePalette() noexcept;

// Enables native Windows 10/11 dark-mode context menus when supported by uxtheme.dll.
void RefreshAppDarkModeSupport() noexcept;

// Applies DWM dark title bar, Win11 rounded corners, and Mica backdrop (Win11 22H2+).
// Returns true if Mica backdrop is active (caller should clear D2D target with transparent alpha).
[[nodiscard]] bool ApplyWindowBackdropAndFrame(HWND hwnd, const ThemePalette& palette) noexcept;

[[nodiscard]] D2D1_COLOR_F ColorFromRef(COLORREF ref, float alpha = 1.0f) noexcept;

} // namespace ipotyva::ui
