add_library(ipotyva_core STATIC
    core/App.cpp
    core/App.h
    core/Identifiers.h
    core/SingleInstance.cpp
    core/SingleInstance.h
    desktop/DesktopHost.cpp
    desktop/DesktopHost.h
    desktop/DesktopTopology.cpp
    desktop/DesktopTopology.h
    diag/Log.cpp
    diag/Log.h
    display/MonitorManager.cpp
    display/MonitorManager.h
    media/MfRuntime.cpp
    media/MfRuntime.h
    media/VideoSource.cpp
    media/VideoSource.h
    policy/PlaybackPolicy.cpp
    policy/PlaybackPolicy.h
    policy/PolicyRules.cpp
    policy/PolicyRules.h
    render/D3D11Context.cpp
    render/D3D11Context.h
    render/ScaleLayout.cpp
    render/ScaleLayout.h
    render/VideoRenderer.cpp
    render/VideoRenderer.h
    sys/Hardening.cpp
    sys/Hardening.h
    util/Text.cpp
    util/Text.h
    util/UniqueHandle.h)

target_include_directories(ipotyva_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${PROJECT_BINARY_DIR}/generated)
ipotyva_apply_flags(ipotyva_core)

# Windows SDK only. Nothing else may ever be added here.
# Note: mfplat.dll is loaded dynamically at runtime so Windows N/KN editions fail gracefully;
# mfuuid is a static GUID library with zero runtime DLL dependency.
target_link_libraries(ipotyva_core PUBLIC
    kernel32 user32 gdi32 shell32 shcore wtsapi32 ole32 oleaut32
    d3d11 dxgi dwmapi uuid mfuuid)

configure_file(${PROJECT_SOURCE_DIR}/res/app.manifest.in ${PROJECT_BINARY_DIR}/generated/app.manifest @ONLY)

add_executable(Ipotyva WIN32
    main.cpp
    ${PROJECT_SOURCE_DIR}/res/app.rc
    ${PROJECT_BINARY_DIR}/generated/app.manifest)
target_include_directories(Ipotyva PRIVATE ${PROJECT_SOURCE_DIR}/res)
target_link_libraries(Ipotyva PRIVATE ipotyva_core)
ipotyva_apply_flags(Ipotyva)

install(TARGETS Ipotyva RUNTIME DESTINATION bin)
install(FILES $<TARGET_PDB_FILE:Ipotyva> DESTINATION symbols OPTIONAL)
