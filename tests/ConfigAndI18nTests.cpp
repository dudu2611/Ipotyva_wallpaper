// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#include "TestFramework.h"

#include "config/Config.h"
#include "i18n/Strings.h"
#include "ui/VideoThumbnail.h"

#include <windows.h>

#include <cstdint>
#include <cwchar>

IPO_TEST(Config_RoundTripFullUnicode)
{
    ipotyva::config::AppConfig in{};
    in.videoPath = L"C:\\Users\\User\\Vídeos\\aurora #1 (100%).mp4";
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

IPO_TEST(Config_DeterministicFuzzTorture)
{
    // Deterministic xorshift64* fuzzer exercising 512 adversarial/corrupt/binary INI payloads
    // to verify ParseConfigIni and SerializeConfigIni never crash, throw, or violate invariants.
    std::uint64_t state = 0x9E3779B97F4A7C15ULL;
    const auto nextByte = [&state]() noexcept -> char {
        state ^= state >> 12;
        state ^= state << 25;
        state ^= state >> 27;
        return static_cast<char>((state * 0x2545F4914F6CDD1DULL) >> 56);
    };

    constexpr std::string_view kTokens[] = {
        "[video]\n", "[policy]\n", "[ui]\n", "path=", "scale=", "language=",
        "pause_on_fullscreen=", "pause_on_maximized=", "pause_on_battery=", "pause_on_rdp=",
        "\xEF\xBB\xBF", "\r\n", std::string_view("\0", 1), ";comment\n", "#comment\n", "fill", "fit",
        "stretch", "center", "pt-BR", "en-US", "auto", "0", "1", "true", "false", "\xFF\xFE\xC3\x28",
    };

    for (int iter = 0; iter < 512; ++iter)
    {
        std::string payload;
        const std::size_t len = static_cast<std::size_t>(static_cast<unsigned char>(nextByte())) * 4 + 1;
        payload.reserve(len);
        if ((iter & 1) == 0)
        {
            // Structured mutation: splice valid tokens (including embedded NULs) with random corrupt bytes.
            for (int parts = 0; parts < 12; ++parts)
            {
                const std::size_t idx =
                    static_cast<std::size_t>(static_cast<unsigned char>(nextByte())) % ARRAYSIZE(kTokens);
                payload.append(kTokens[idx].data(), kTokens[idx].size());
                payload.push_back(nextByte());
            }
        }
        else
        {
            // Pure binary noise including embedded NULs and invalid UTF-8 sequences.
            for (std::size_t i = 0; i < len; ++i)
            {
                payload.push_back(nextByte());
            }
        }

        const ipotyva::config::AppConfig parsed = ipotyva::config::ParseConfigIni(payload);
        // Invariant: parsed video path must never contain embedded NULs or exceed max value size.
        IPO_CHECK(parsed.videoPath.find(L'\0') == std::wstring::npos);
        IPO_CHECK(parsed.videoPath.size() <= 4096);

        // Invariant: serializing any parsed config and reparsing must always be idempotent.
        const std::string serialized = ipotyva::config::SerializeConfigIni(parsed);
        const ipotyva::config::AppConfig reparsed = ipotyva::config::ParseConfigIni(serialized);
        IPO_CHECK(reparsed.scaleMode == parsed.scaleMode);
        IPO_CHECK(reparsed.language == parsed.language);
        IPO_CHECK(reparsed.policy.pauseOnFullscreen == parsed.policy.pauseOnFullscreen);
        IPO_CHECK(reparsed.policy.pauseOnMaximized == parsed.policy.pauseOnMaximized);
        IPO_CHECK(reparsed.policy.pauseOnBattery == parsed.policy.pauseOnBattery);
        IPO_CHECK(reparsed.policy.pauseOnRemoteSession == parsed.policy.pauseOnRemoteSession);
    }

    // Oversized input (> kMaxConfigBytes) must truncate safely without OOM or hang.
    std::string oversized(ipotyva::config::kMaxConfigBytes + 4096, 'X');
    oversized.insert(0, "[policy]\npause_on_battery=0\n");
    const auto cfg = ipotyva::config::ParseConfigIni(oversized);
    IPO_CHECK(!cfg.policy.pauseOnBattery);
}
