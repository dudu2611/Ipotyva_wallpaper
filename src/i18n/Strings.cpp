// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#include "i18n/Strings.h"

#include <windows.h>

#include <array>
#include <cwctype>

namespace ipotyva::i18n
{
namespace
{

constexpr std::size_t kStringCount = static_cast<std::size_t>(StringId::Count);

constexpr std::array<const wchar_t*, kStringCount> kPtBr = {
    L"Ipotyva",
    L"Em reprodução",
    L"Pausado",
    L"Nenhum vídeo selecionado",
    L"Erro ao abrir vídeo",
    L"1 monitor",
    L"monitores",

    L"VÍDEO ATUAL",
    L"Nenhum vídeo selecionado",
    L"Escolha um vídeo MP4 (H.264) para rodar em loop na área de trabalho.",
    L"Escolher vídeo…",
    L"Pausar",
    L"Retomar",
    L"Remover",

    L"EXIBIÇÃO",
    L"Ajuste na tela",
    L"Preencher (recortar)",
    L"Ajustar (com barras)",
    L"Esticar",
    L"Centralizar",
    L"Mesmo vídeo em loop em 1 monitor",
    L"Mesmo vídeo em loop em %zu monitores",

    L"ECONOMIA E PAUSAS AUTOMÁTICAS",
    L"Pausar com aplicativo em tela cheia",
    L"Pausar com aplicativo maximizado",
    L"Pausar na bateria ou economia de energia",
    L"Pausar em Área de Trabalho Remota (RDP)",
    L"Tela bloqueada e monitor desligado pausam sempre.",

    L"SISTEMA",
    L"Iniciar com o Windows",
    L"Idioma",
    L"Automático (Sistema)",
    L"Português (Brasil)",
    L"English (US)",

    L"Pasta de dados",
    L"Restaurar wallpaper",
    L"Sobre",

    L"Configurações…",
    L"Escolher vídeo…",
    L"Pausar",
    L"Retomar",
    L"Sair e restaurar wallpaper",
    L"Ipotyva — Em reprodução",
    L"Ipotyva — Pausado",
    L"Ipotyva — Nenhum vídeo selecionado",
    L"Ipotyva — Erro ao abrir vídeo",

    L"manual",
    L"tela cheia",
    L"maximizado",
    L"bateria",
    L"RDP",
    L"tela bloqueada",
    L"monitor desligado",
    L"suspenso",

    L"Vídeos suportados (*.mp4;*.m4v;*.mov;*.mkv;*.webm;*.wmv)",
    L"Todos os arquivos (*.*)",
    L"Escolher vídeo para o wallpaper",

    L"Sobre o Ipotyva",
    L"Ipotyva %s\n\nWallpaper de vídeo leve e blindado para Windows 10 e 11.\n"
    L"C++20 + Win32 / Direct3D 11 / Media Foundation (zero bibliotecas de terceiros).\n\n"
    L"Software livre sob licença GNU GPL v3.0 ou posterior.",

    L"Media Feature Pack ausente",
    L"Esta edição N/KN do Windows não inclui o Media Foundation. Instale o Media Feature Pack nas configurações do Windows.",
    L"Não foi possível abrir o vídeo",
    L"Verifique se o arquivo existe e usa um codec suportado nesta edição do Windows (recomendado: MP4 H.264).",
};

constexpr std::array<const wchar_t*, kStringCount> kEnUs = {
    L"Ipotyva",
    L"Playing",
    L"Paused",
    L"No video selected",
    L"Failed to open video",
    L"1 monitor",
    L"monitors",

    L"CURRENT VIDEO",
    L"No video selected",
    L"Choose an MP4 (H.264) video to loop behind your desktop icons.",
    L"Choose video…",
    L"Pause",
    L"Resume",
    L"Remove",

    L"DISPLAY",
    L"Screen fit",
    L"Fill (crop)",
    L"Fit (letterbox)",
    L"Stretch",
    L"Center",
    L"Same looping video on 1 monitor",
    L"Same looping video across %zu monitors",

    L"POWER & AUTO-PAUSE",
    L"Pause when an app is fullscreen",
    L"Pause when an app is maximized",
    L"Pause on battery or Energy Saver",
    L"Pause in Remote Desktop (RDP)",
    L"Lock screen and display off always pause.",

    L"SYSTEM",
    L"Start with Windows",
    L"Language",
    L"Automatic (System)",
    L"Português (Brasil)",
    L"English (US)",

    L"Data folder",
    L"Restore wallpaper",
    L"About",

    L"Settings…",
    L"Choose video…",
    L"Pause",
    L"Resume",
    L"Exit and restore wallpaper",
    L"Ipotyva — Playing",
    L"Ipotyva — Paused",
    L"Ipotyva — No video selected",
    L"Ipotyva — Failed to open video",

    L"manual",
    L"fullscreen",
    L"maximized",
    L"battery",
    L"RDP",
    L"locked",
    L"display off",
    L"suspended",

    L"Supported videos (*.mp4;*.m4v;*.mov;*.mkv;*.webm;*.wmv)",
    L"All files (*.*)",
    L"Choose wallpaper video",

    L"About Ipotyva",
    L"Ipotyva %s\n\nLightweight, hardened video wallpaper for Windows 10 and 11.\n"
    L"C++20 + Win32 / Direct3D 11 / Media Foundation (zero third-party libraries).\n\n"
    L"Free software licensed under GNU GPL v3.0 or later.",

    L"Media Feature Pack missing",
    L"This Windows N/KN edition does not include Media Foundation. Install the Media Feature Pack in Windows Optional Features.",
    L"Could not open video",
    L"Check that the file exists and uses a codec supported by this Windows edition (recommended: MP4 H.264).",
};

static_assert(kPtBr.size() == kStringCount && kEnUs.size() == kStringCount);
static_assert(kPtBr[kStringCount - 1] != nullptr && kEnUs[kStringCount - 1] != nullptr);

bool EqualsIgnoreCase(std::wstring_view a, std::wstring_view b) noexcept
{
    if (a.size() != b.size())
    {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i)
    {
        if (std::towlower(a[i]) != std::towlower(b[i]))
        {
            return false;
        }
    }
    return true;
}

} // namespace

Language ResolveLanguage(Language preference) noexcept
{
    if (preference == Language::PtBr || preference == Language::EnUs)
    {
        return preference;
    }
    const LANGID uiLang = ::GetUserDefaultUILanguage();
    return (PRIMARYLANGID(uiLang) == LANG_PORTUGUESE) ? Language::PtBr : Language::EnUs;
}

std::optional<Language> ParseLanguage(std::wstring_view text) noexcept
{
    if (EqualsIgnoreCase(text, L"auto"))
    {
        return Language::Auto;
    }
    if (EqualsIgnoreCase(text, L"pt-BR") || EqualsIgnoreCase(text, L"pt"))
    {
        return Language::PtBr;
    }
    if (EqualsIgnoreCase(text, L"en-US") || EqualsIgnoreCase(text, L"en"))
    {
        return Language::EnUs;
    }
    return std::nullopt;
}

const wchar_t* LanguageConfigValue(Language language) noexcept
{
    switch (language)
    {
    case Language::Auto:
        return L"auto";
    case Language::PtBr:
        return L"pt-BR";
    case Language::EnUs:
        return L"en-US";
    }
    return L"auto";
}

const wchar_t* Tr(Language language, StringId id) noexcept
{
    const auto idx = static_cast<std::size_t>(id);
    if (idx >= kStringCount)
    {
        return L"";
    }
    const Language resolved = ResolveLanguage(language);
    return (resolved == Language::PtBr) ? kPtBr[idx] : kEnUs[idx];
}

const wchar_t* PauseReasonLabel(Language language, policy::PauseReason reason) noexcept
{
    switch (reason)
    {
    case policy::PauseReason::Manual:
        return Tr(language, StringId::ReasonManual);
    case policy::PauseReason::FullscreenApp:
        return Tr(language, StringId::ReasonFullscreen);
    case policy::PauseReason::MaximizedApp:
        return Tr(language, StringId::ReasonMaximized);
    case policy::PauseReason::BatteryOrPowerSaver:
        return Tr(language, StringId::ReasonBattery);
    case policy::PauseReason::RemoteSession:
        return Tr(language, StringId::ReasonRdp);
    case policy::PauseReason::SessionLocked:
        return Tr(language, StringId::ReasonLocked);
    case policy::PauseReason::DisplayOff:
        return Tr(language, StringId::ReasonDisplayOff);
    case policy::PauseReason::SystemSuspended:
        return Tr(language, StringId::ReasonSuspended);
    case policy::PauseReason::None:
        return L"";
    }
    return L"";
}

} // namespace ipotyva::i18n
