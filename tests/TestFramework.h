// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
//
// Tiny self-contained test framework (no third-party dependencies).
#pragma once

#include <cstdio>
#include <vector>

namespace ipotyva::test
{

struct TestCase
{
    const char* name;
    void (*fn)();
};

inline std::vector<TestCase>& Registry()
{
    static std::vector<TestCase> tests;
    return tests;
}

inline int& FailureCount()
{
    static int failures = 0;
    return failures;
}

struct Registrar
{
    Registrar(const char* name, void (*fn)()) { Registry().push_back({name, fn}); }
};

inline void ReportFailure(const char* expr, const char* file, int line)
{
    std::fprintf(stderr, "    FAILED: %s (%s:%d)\n", expr, file, line);
    ++FailureCount();
}

} // namespace ipotyva::test

#define IPO_TEST(name)                                                                                    \
    static void name();                                                                                    \
    static const ::ipotyva::test::Registrar name##_registrar{#name, &name};                                \
    static void name()

#define IPO_CHECK(expr)                                                                                    \
    do                                                                                                     \
    {                                                                                                      \
        if (!(expr))                                                                                       \
        {                                                                                                  \
            ::ipotyva::test::ReportFailure(#expr, __FILE__, __LINE__);                                     \
        }                                                                                                  \
    } while (false)
