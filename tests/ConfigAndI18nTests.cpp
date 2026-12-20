// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#include "TestFramework.h"

#include "config/Config.h"
#include "i18n/Strings.h"
#include "ui/VideoThumbnail.h"

#include <cwchar>

IPO_TEST(Config_RoundTripFullUnicode)
{
    ipotyva::config::AppConfig in{};
    in.videoPath = L"C:\\Users\\Eduardo\\Vídeos\\aurora #1 (100%).mp4";
    in.scaleMode = ipotyva::render::ScaleMode::Fit;
    in.policy.pauseOnFullscreen = true;
    in.policy.pauseOnMaximized = false;
    in.policy.pauseOnBattery = false;
    in.policy.pauseOnRemoteSession = true;
    in.language = ipotyva::i18n::Language::PtBr;

    const std::string ini = ipotyva::config::SerializeConfigIni(in);
    const ipotyva::config::AppConfig out = ipotyva::config::ParseConfigIni(ini);

    IPO_CHECK(out.videoPath == in.videoPath);
    IPO_CHECK(out.scaleMode == in.scaleMode);
    IPO_CHECK(out.policy.pauseOnFullscreen == in.policy.pauseOnFullscreen);
    IPO_CHECK(out.policy.pauseOnMaximized == in.policy.pauseOnMaximized);
    IPO_CHECK(out.policy.pauseOnBattery == in.policy.pauseOnBattery);
    IPO_CHECK(out.policy.pauseOnRemoteSession == in.policy.pauseOnRemoteSession);
    IPO_CHECK(out.language == in.language);
}

IPO_TEST(Config_HandlesBomCommentsAndWhitespace)
{
    const std::string ini =
        "\xEF\xBB\xBF"
        "; leading comment\r\n"
        "# another comment\r\n"
        "  [VIDEO]  \r\n"
        "  path = C:\\test\\clip.mp4  \r\n"
        "  scale = STRETCH \r\n"
        "[policy]\n"
        "pause_on_fullscreen = false\n"
        "pause_on_maximized = off\n"
        "pause_on_battery = 0\n"
        "pause_on_rdp = no\n"
        "[ui]\n"
        "language = en-US\n";

    const auto cfg = ipotyva::config::ParseConfigIni(ini);
    IPO_CHECK(cfg.videoPath == L"C:\\test\\clip.mp4");
    IPO_CHECK(cfg.scaleMode == ipotyva::render::ScaleMode::Stretch);
    IPO_CHECK(!cfg.policy.pauseOnFullscreen);
    IPO_CHECK(!cfg.policy.pauseOnMaximized);
    IPO_CHECK(!cfg.policy.pauseOnBattery);
    IPO_CHECK(!cfg.policy.pauseOnRemoteSession);
    IPO_CHECK(cfg.language == ipotyva::i18n::Language::EnUs);
}

IPO_TEST(Config_MalformedAndAdversarialInputSafe)
{
    // Invalid UTF-8, oversized values, garbage sections, missing '=', CRLF injection attempt
    std::string hostile = "[video]\npath=valid.mp4\n[video]\npath=\xC3\x28\nscale=bogus\n";
    hostile += "path=" + std::string(10000, 'A') + "\n";
    hostile += "garbage_no_equals\n[unknown]\nfoo=bar\n";

    const auto cfg = ipotyva::config::ParseConfigIni(hostile);
    // Invalid UTF-8 and >4096-byte path must be ignored, preserving the earlier valid value.
    IPO_CHECK(cfg.videoPath == L"valid.mp4");
    IPO_CHECK(cfg.scaleMode == ipotyva::render::ScaleMode::Fill);

    // Serializer must strip newlines from paths to prevent INI line injection.
    ipotyva::config::AppConfig injected{};
    injected.videoPath = L"a.mp4\n[policy]\npause_on_fullscreen=0";
    const auto reparsed = ipotyva::config::ParseConfigIni(ipotyva::config::SerializeConfigIni(injected));
    IPO_CHECK(reparsed.policy.pauseOnFullscreen);
}

IPO_TEST(I18n_AllStringIdsNonEmptyInBothLanguages)
{
    using ipotyva::i18n::Language;
    using ipotyva::i18n::StringId;
    using ipotyva::i18n::Tr;

    for (std::size_t i = 0; i < static_cast<std::size_t>(StringId::Count); ++i)
    {
        const auto id = static_cast<StringId>(i);
        const wchar_t* pt = Tr(Language::PtBr, id);
        const wchar_t* en = Tr(Language::EnUs, id);
        IPO_CHECK(pt != nullptr && std::wcslen(pt) > 0);
        IPO_CHECK(en != nullptr && std::wcslen(en) > 0);
    }

    IPO_CHECK(ipotyva::i18n::ParseLanguage(L"auto") == Language::Auto);
    IPO_CHECK(ipotyva::i18n::ParseLanguage(L"pt-br") == Language::PtBr);
    IPO_CHECK(ipotyva::i18n::ParseLanguage(L"EN-US") == Language::EnUs);
    IPO_CHECK(!ipotyva::i18n::ParseLanguage(L"fr-FR").has_value());
}

IPO_TEST(VideoMetadata_FormatsBothLocales)
{
    ipotyva::ui::VideoMetadata meta{};
    meta.valid = true;
    meta.width = 1920;
    meta.height = 1080;
    meta.fps = 29.97;
    meta.codec = L"H.264";
    meta.fileSizeBytes = 14'889'779; // ~14.2 MB

    const std::wstring pt = ipotyva::ui::FormatVideoMetadataLine(meta, /*portugueseDecimal=*/true);
    const std::wstring en = ipotyva::ui::FormatVideoMetadataLine(meta, /*portugueseDecimal=*/false);
    IPO_CHECK(pt == L"1920\u00D71080 \u00B7 30 fps \u00B7 H.264 \u00B7 14,2 MB");
    IPO_CHECK(en == L"1920\u00D71080 \u00B7 30 fps \u00B7 H.264 \u00B7 14.2 MB");
}
