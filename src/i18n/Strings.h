// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
//
// Compile-time verified bilingual string table (pt-BR and en-US). Zero heap allocations.
#pragma once

#include "policy/PolicyRules.h"

#include <optional>
#include <string_view>

namespace ipotyva::i18n
{

enum class Language
{
    Auto,
    PtBr,
    EnUs,
};

enum class StringId
{
    AppTitle,
    StatusPlaying,
    StatusPaused,
    StatusNoVideo,
    StatusError,
    MonitorsSingular,
    MonitorsPlural,

    SectionCurrentVideo,
    NoVideoTitle,
    NoVideoSubtitle,
    BtnChooseVideo,
    BtnPause,
    BtnResume,
    BtnRemove,

    SectionDisplay,
    LabelScaleMode,
    ScaleFill,
    ScaleFit,
    ScaleStretch,
    ScaleCenter,
    MonitorsLoopSingle,
    MonitorsLoopMulti,

    SectionPower,
    CheckPauseFullscreen,
    CheckPauseMaximized,
    CheckPauseBattery,
    CheckPauseRdp,
    NoteAlwaysPause,

    SectionSystem,
    CheckAutostart,
    LabelLanguage,
    LangAuto,
    LangPtBr,
    LangEnUs,

    LinkOpenLogs,
    LinkRestoreWallpaper,
    LinkAbout,

    TrayOpenSettings,
    TrayChooseVideo,
    TrayPause,
    TrayResume,
    TrayExitRestore,
    TrayTipPlaying,
    TrayTipPaused,
    TrayTipIdle,
    TrayTipError,

    ReasonManual,
    ReasonFullscreen,
    ReasonMaximized,
    ReasonBattery,
    ReasonRdp,
    ReasonLocked,
    ReasonDisplayOff,
    ReasonSuspended,

    DialogVideoFilter,
    DialogAllFilesFilter,
    DialogOpenTitle,

    AboutTitle,
    AboutBody,

    ErrMissingMediaPackTitle,
    ErrMissingMediaPackBody,
    ErrVideoOpenTitle,
    ErrVideoOpenBody,

    Count,
};

[[nodiscard]] Language ResolveLanguage(Language preference) noexcept;
[[nodiscard]] std::optional<Language> ParseLanguage(std::wstring_view text) noexcept;
[[nodiscard]] const wchar_t* LanguageConfigValue(Language language) noexcept;

// Returns the localized string for a resolved language (PtBr or EnUs). Passing Auto resolves automatically.
[[nodiscard]] const wchar_t* Tr(Language language, StringId id) noexcept;
[[nodiscard]] const wchar_t* PauseReasonLabel(Language language, policy::PauseReason reason) noexcept;

} // namespace ipotyva::i18n
