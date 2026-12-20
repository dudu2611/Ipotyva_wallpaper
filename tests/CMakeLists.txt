add_executable(ipotyva_tests
    ConfigAndI18nTests.cpp
    DesktopTopologyTests.cpp
    DiagnosticsTests.cpp
    MonitorManagerTests.cpp
    PlaybackPolicyTests.cpp
    ScaleLayoutTests.cpp
    TestFramework.h
    TestMain.cpp
    UtilTests.cpp)
target_link_libraries(ipotyva_tests PRIVATE ipotyva_core)
ipotyva_apply_flags(ipotyva_tests)

add_test(NAME ipotyva_tests COMMAND ipotyva_tests)
