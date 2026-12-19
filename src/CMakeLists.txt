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
target_link_libraries(ipotyva_core PUBLIC kernel32 user32 gdi32 ole32)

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
