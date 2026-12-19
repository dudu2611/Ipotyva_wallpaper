// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Ipotyva contributors
#include "TestFramework.h"

int main()
{
    using namespace ipotyva::test;
    int failedTests = 0;
    for (const auto& test : Registry())
    {
        const int before = FailureCount();
        std::printf("[ RUN  ] %s\n", test.name);
        test.fn();
        const bool ok = FailureCount() == before;
        std::printf("[ %s ] %s\n", ok ? " OK " : "FAIL", test.name);
        if (!ok)
        {
            ++failedTests;
        }
    }
    std::printf("\n%zu test(s), %d failed\n", Registry().size(), failedTests);
    return failedTests == 0 ? 0 : 1;
}
