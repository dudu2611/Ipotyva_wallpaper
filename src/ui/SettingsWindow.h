// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
//
// Native Win32 + Direct2D/DirectWrite single-column Settings window matching docs/DESIGN.pt-BR.md.
// Supports Windows 11 Mica backdrop, Light/Dark/High Contrast live switching, PerMonitorV2 DPI,
// static 16:9 video preview, bilingual pt-BR/en-US UI, and full keyboard navigation.
#pragma once

#include "config/Config.h"
#include "policy/PolicyRules.h"
#include "ui/Theme.h"
#include "ui/TrayIcon.h"
#include "ui/VideoThumbnail.h"
#include "util/UniqueHandle.h"

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <array>
#include <cstddef>
#include <string>

namespace ipotyva::ui
{

struct SettingsViewState
{
    config::AppConfig config{};
    bool autostartEnabled = false;
    TrayState playbackState = TrayState::Idle;
    policy::PauseReason pauseReason = policy::PauseReason::None;
    std::size_t monitorCount = 1;
    LONG primaryMonitorWidth = 0;
    LONG primaryMonitorHeight = 0;
    VideoMetadata videoMeta{};
};

struct SettingsCallbacks
{
    void* context = nullptr;
    void (*onChooseVideo)(void* ctx) noexcept = nullptr;
    void (*onTogglePause)(void* ctx) noexcept = nullptr;
    void (*onRemoveVideo)(void* ctx) noexcept = nullptr;
    void (*onScaleModeChanged)(void* ctx, render::ScaleMode mode) noexcept = nullptr;
    void (*onPolicyChanged)(void* ctx, const policy::PolicyConfig& policy) noexcept = nullptr;
    void (*onAutostartChanged)(void* ctx, bool enabled) noexcept = nullptr;
    void (*onLanguageChanged)(void* ctx, i18n::Language language) noexcept = nullptr;
    void (*onOpenDataFolder)(void* ctx) noexcept = nullptr;
    void (*onRestoreWallpaper)(void* ctx) noexcept = nullptr;
};

class SettingsWindow
{
public:
    SettingsWindow() = default;
    ~SettingsWindow();

    SettingsWindow(const SettingsWindow&) = delete;
    SettingsWindow& operator=(const SettingsWindow&) = delete;

    // Shows (creating lazily if needed) and brings the Settings window to the foreground.
    void Show(HINSTANCE instance, const SettingsViewState& state, const SettingsCallbacks& callbacks) noexcept;
    void Hide() noexcept;
    void Destroy() noexcept;

    // Updates displayed state and repaints if visible.
    void UpdateState(const SettingsViewState& state, bool thumbnailChanged) noexcept;
    void RefreshTheme() noexcept;

    [[nodiscard]] HWND Hwnd() const noexcept { return hwnd_.Get(); }
    [[nodiscard]] bool IsVisible() const noexcept;

    // Opens a localized native IFileOpenDialog for choosing a local video file.
    [[nodiscard]] static std::wstring PickVideoFile(HWND owner, i18n::Language language) noexcept;

private:
    enum class ControlId
    {
        None = -1,
        ChooseVideo = 0,
        PauseResume,
        RemoveVideo,
        ScaleDropdown,
        CheckFullscreen,
        CheckMaximized,
        CheckBattery,
        CheckRdp,
        CheckAutostart,
        LanguageDropdown,
        LinkDataFolder,
        LinkRestoreWallpaper,
        LinkAbout,
        Count,
    };

    bool EnsureCreated(HINSTANCE instance) noexcept;
    bool EnsureD2DFactories() noexcept;
    bool EnsureRenderTarget() noexcept;
    void DiscardRenderTarget() noexcept;
    void RebuildThumbBitmap() noexcept;
    void RebuildAppIconBitmap() noexcept;
    void UpdateTextFormats() noexcept;
    void LayoutControls() noexcept;
    void Paint() noexcept;
    void DrawCard(const D2D1_RECT_F& rect) noexcept;
    void DrawButton(ControlId id, const wchar_t* label, bool primary, bool enabled) noexcept;
    void DrawDropdown(ControlId id, const wchar_t* valueText) noexcept;
    void DrawCheckbox(ControlId id, const wchar_t* label, bool checked) noexcept;
    void DrawFooterLink(ControlId id, const wchar_t* label) noexcept;

    [[nodiscard]] ControlId HitTest(float dipX, float dipY) const noexcept;
    [[nodiscard]] bool IsControlEnabled(ControlId id) const noexcept;
    void ActivateControl(ControlId id) noexcept;
    [[nodiscard]] UINT TrackDropdownMenu(ControlId id, HMENU menu) noexcept;
    void ShowScaleMenu() noexcept;
    void ShowLanguageMenu() noexcept;
    void ShowAboutDialog() noexcept;
    void MoveFocus(int delta) noexcept;
    void ResizeWindowForDpi(UINT newDpi, const RECT* suggestedRect) noexcept;

    LRESULT HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) noexcept;
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) noexcept;

    HINSTANCE instance_ = nullptr;
    util::UniqueWindow hwnd_;
    bool classRegistered_ = false;
    UINT dpi_ = 96;
    ThemePalette theme_{};
    bool micaActive_ = false;
    SettingsViewState state_{};
    SettingsCallbacks callbacks_{};

    // Direct2D / DirectWrite resources
    Microsoft::WRL::ComPtr<ID2D1Factory> d2dFactory_;
    Microsoft::WRL::ComPtr<IDWriteFactory> dwriteFactory_;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> rt_;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> brush_;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> appIconBitmap_;
    Microsoft::WRL::ComPtr<ID2D1Bitmap> thumbBitmap_;
    bool thumbDirty_ = true;

    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmtTitle_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmtSection_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmtBody_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmtCardTitle_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmtSmall_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmtSmallWrap_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmtSmallSingle_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat> fmtButton_;

    std::array<D2D1_RECT_F, static_cast<std::size_t>(ControlId::Count)> controlRects_{};
    ControlId hovered_ = ControlId::None;
    ControlId pressed_ = ControlId::None;
    ControlId focused_ = ControlId::None;
    ControlId openDropdown_ = ControlId::None;
    ControlId suppressDropdownClick_ = ControlId::None;
    ULONGLONG suppressDropdownUntilTick_ = 0;
    bool trackingMouse_ = false;
};

} // namespace ipotyva::ui
