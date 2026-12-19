# Compiler/linker hardening and optimization flags shared by every Ipotyva target.
# Usage: ipotyva_apply_flags(<target>)

include_guard(GLOBAL)

# Detect target architecture (works for Ninja + vcvars and for VS generators)
if(CMAKE_GENERATOR_PLATFORM)
    string(TOUPPER "${CMAKE_GENERATOR_PLATFORM}" _ipo_arch)
elseif(CMAKE_CXX_COMPILER_ARCHITECTURE_ID)
    string(TOUPPER "${CMAKE_CXX_COMPILER_ARCHITECTURE_ID}" _ipo_arch)
else()
    set(_ipo_arch "X64")
endif()
set(IPOTYVA_ARCH "${_ipo_arch}" CACHE INTERNAL "Target architecture")
message(STATUS "Ipotyva target architecture: ${IPOTYVA_ARCH}")

function(ipotyva_apply_flags target)
    target_compile_features(${target} PRIVATE cxx_std_20)

    # Definitions are shared with the resource compiler (rc.exe) on purpose.
    target_compile_definitions(${target} PRIVATE
        UNICODE _UNICODE
        WIN32_LEAN_AND_MEAN NOMINMAX STRICT
        _WIN32_WINNT=0x0A00          # Windows 10
        WINVER=0x0A00
        NTDDI_VERSION=0x0A000007     # NTDDI_WIN10_19H1 (1903, build 18362)
        $<$<CONFIG:Debug>:IPOTYVA_DEBUG=1>)

    set(_cxx_opts
        /permissive- /Zc:__cplusplus /Zc:preprocessor /Zc:inline /Zc:throwingNew
        /utf-8 /W4 /sdl /GS /guard:cf /EHsc /GR- /diagnostics:caret)
    if(IPOTYVA_WERROR)
        list(APPEND _cxx_opts /WX)
    endif()
    if(IPOTYVA_SPECTRE)
        list(APPEND _cxx_opts /Qspectre)
    endif()
    if(IPOTYVA_ANALYZE)
        # Static analysis of our code only; SDK headers are treated as external.
        list(APPEND _cxx_opts /analyze /analyze:external- /external:anglebrackets /external:W0)
    endif()

    # Options only for the C++ compiler; rc.exe would reject them.
    target_compile_options(${target} PRIVATE
        "$<$<COMPILE_LANGUAGE:CXX>:${_cxx_opts}>"
        "$<$<AND:$<COMPILE_LANGUAGE:CXX>,$<NOT:$<CONFIG:Debug>>>:/O2;/Oi;/Gy;/Gw;/GL>")

    get_target_property(_type ${target} TYPE)
    if(_type STREQUAL "STATIC_LIBRARY")
        set_property(TARGET ${target} APPEND PROPERTY STATIC_LIBRARY_OPTIONS
            "$<$<NOT:$<CONFIG:Debug>>:/LTCG>")
    else()
        target_link_options(${target} PRIVATE
            /DYNAMICBASE /NXCOMPAT /guard:cf /DEBUG:FULL
            "$<$<NOT:$<CONFIG:Debug>>:/LTCG;/OPT:REF;/OPT:ICF;/INCREMENTAL:NO>")
        if(IPOTYVA_ARCH STREQUAL "X64")
            target_link_options(${target} PRIVATE /HIGHENTROPYVA /CETCOMPAT)
        endif()
    endif()
endfunction()
