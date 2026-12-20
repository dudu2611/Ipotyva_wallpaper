cmake_minimum_required(VERSION 3.25)

# Debug info embedded in .obj (/Z7): parallel-build safe, avoids mspdbsrv.exe even during
# compiler checks. The linker still emits a full PDB for every configuration.
set(CMAKE_MSVC_DEBUG_INFORMATION_FORMAT "Embedded")

set(IPOTYVA_VERSION "0.1.0" CACHE STRING "Semantic version (X.Y.Z) injected into VERSIONINFO and UI")
if(NOT IPOTYVA_VERSION MATCHES "^[0-9]+\\.[0-9]+\\.[0-9]+$")
    message(FATAL_ERROR "IPOTYVA_VERSION must match X.Y.Z (got '${IPOTYVA_VERSION}')")
endif()

project(Ipotyva
    VERSION ${IPOTYVA_VERSION}
    DESCRIPTION "Lightweight video wallpaper for Windows 10/11"
    HOMEPAGE_URL "https://github.com/dudu2611/Ipotyva_wallpaper"
    LANGUAGES CXX RC)

if(NOT WIN32)
    message(FATAL_ERROR "Ipotyva targets Windows only.")
endif()
if(NOT MSVC)
    message(FATAL_ERROR "Ipotyva requires the MSVC toolchain (Visual Studio 2022 17.10+ or newer).")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

# Static CRT (/MT, /MTd): single self-contained executable, no VC++ redistributable.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

option(IPOTYVA_SPECTRE   "Compile with /Qspectre (requires Spectre-mitigated libs)" ON)
option(IPOTYVA_WERROR    "Treat warnings as errors" ON)
option(IPOTYVA_BUILD_TESTS "Build unit tests" ON)
option(IPOTYVA_ANALYZE   "Run MSVC code analysis (/analyze)" OFF)

include(cmake/CompilerFlags.cmake)

# Version header generated from project version
string(TIMESTAMP IPOTYVA_BUILD_YEAR "%Y")
configure_file(src/core/Version.h.in ${CMAKE_CURRENT_BINARY_DIR}/generated/Version.h @ONLY)

add_subdirectory(src)

if(IPOTYVA_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
