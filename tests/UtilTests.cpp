// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#include "TestFramework.h"

#include "util/Text.h"
#include "util/UniqueHandle.h"

using ipotyva::util::UniqueHandle;
using ipotyva::util::UniqueResource;

namespace
{

int g_closeCount = 0;

struct FakeTraits
{
    using Type = int;
    static Type Invalid() noexcept { return -1; }
    static void Close(Type) noexcept { ++g_closeCount; }
};

using FakeResource = UniqueResource<FakeTraits>;

} // namespace

IPO_TEST(UniqueResource_ClosesOnDestruction)
{
    g_closeCount = 0;
    {
        FakeResource r{42};
        IPO_CHECK(r.IsValid());
    }
    IPO_CHECK(g_closeCount == 1);
}

IPO_TEST(UniqueResource_MoveTransfersOwnership)
{
    g_closeCount = 0;
    {
        FakeResource a{7};
        FakeResource b{std::move(a)};
        IPO_CHECK(!a.IsValid()); // NOLINT(bugprone-use-after-move): verifying moved-from state
        IPO_CHECK(b.Get() == 7);
        FakeResource c{9};
        c = std::move(b);
        IPO_CHECK(g_closeCount == 1); // old value 9 closed
    }
    IPO_CHECK(g_closeCount == 2);
}

IPO_TEST(UniqueResource_ReleaseDoesNotClose)
{
    g_closeCount = 0;
    {
        FakeResource r{5};
        IPO_CHECK(r.Release() == 5);
        IPO_CHECK(!r.IsValid());
    }
    IPO_CHECK(g_closeCount == 0);
}

IPO_TEST(UniqueHandle_RealEvent)
{
    UniqueHandle event{::CreateEventW(nullptr, TRUE, FALSE, nullptr)};
    IPO_CHECK(event.IsValid());
    IPO_CHECK(::SetEvent(event.Get()) != FALSE);
}

IPO_TEST(Text_RoundTrip)
{
    const std::string utf8 = "Ipotyva \xC3\xA1\xC3\xA7\xC3\xA3o \xF0\x9F\x8C\xB8"; // "Ipotyva ação 🌸"
    const auto wide = ipotyva::util::Utf8ToWide(utf8);
    IPO_CHECK(wide.has_value());
    const auto back = ipotyva::util::WideToUtf8(*wide);
    IPO_CHECK(back.has_value());
    IPO_CHECK(*back == utf8);
}

IPO_TEST(Text_RejectsInvalidUtf8)
{
    IPO_CHECK(!ipotyva::util::Utf8ToWide("\xC3\x28").has_value());
    IPO_CHECK(!ipotyva::util::WideToUtf8(std::wstring(1, static_cast<wchar_t>(0xD800))).has_value());
}

IPO_TEST(Text_Empty)
{
    IPO_CHECK(ipotyva::util::Utf8ToWide("").value().empty());
    IPO_CHECK(ipotyva::util::WideToUtf8(L"").value().empty());
}
