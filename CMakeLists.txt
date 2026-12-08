cmake_minimum_required(VERSION 3.25)
project(silenwm VERSION 1.0.0 LANGUAGES C CXX
    DESCRIPTION "SilenWM - A tiling-first Wayland desktop")

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(GNUInstallDirs)
include(CTest)
option(SILENWM_SANITIZERS "Enable AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
if(SILENWM_SANITIZERS)
    if(NOT CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        message(FATAL_ERROR "SILENWM_SANITIZERS requires GCC or Clang")
    endif()
    add_compile_options(-fsanitize=address,undefined -fno-omit-frame-pointer)
    add_link_options(-fsanitize=address,undefined)
endif()
execute_process(COMMAND git rev-parse --short HEAD WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    OUTPUT_VARIABLE SILENWM_REVISION OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
configure_file(cmake/version.hpp.in generated/silenwm/version.hpp @ONLY)
add_library(silenwm_version INTERFACE)
target_include_directories(silenwm_version INTERFACE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_compile_definitions(silenwm_version INTERFACE SILENWM_BUILD_TYPE="$<CONFIG>")
find_package(PkgConfig REQUIRED)
pkg_check_modules(JSONCPP REQUIRED IMPORTED_TARGET jsoncpp)

option(SILENWM_BUILD_COMPOSITOR "Build the wlroots compositor" ON)
option(SILENWM_BUILD_SHELL "Build the Qt 6 panel and launcher" ${SILENWM_BUILD_COMPOSITOR})

if(SILENWM_BUILD_COMPOSITOR OR BUILD_TESTING)
    add_library(silenwm_tiling STATIC src/core/tiling.cpp)
    target_include_directories(silenwm_tiling PUBLIC include)
    target_compile_options(silenwm_tiling PRIVATE -Wall -Wextra)
endif()

if(BUILD_TESTING)
    add_executable(silenwm-tiling-test tests/tiling.cpp)
    target_link_libraries(silenwm-tiling-test PRIVATE silenwm_tiling)
    add_test(NAME tiling COMMAND silenwm-tiling-test)
endif()

add_executable(silenctl src/ipc/silenctl.cpp)
target_link_libraries(silenctl PRIVATE PkgConfig::JSONCPP silenwm_version)
target_compile_options(silenctl PRIVATE -Wall -Wextra)
install(TARGETS silenctl RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

if(SILENWM_BUILD_COMPOSITOR OR SILENWM_BUILD_SHELL)
    find_package(Threads REQUIRED)
    find_package(tomlplusplus REQUIRED)
    find_program(WAYLAND_SCANNER wayland-scanner REQUIRED)
    pkg_check_modules(XKBCOMMON REQUIRED IMPORTED_TARGET xkbcommon)
    # Ship the layer-shell XML so distributions without a wlr-protocols package
    # can build without fetching an extra source archive.
    find_file(LAYER_SHELL_XML wlr-layer-shell-unstable-v1.xml
        HINTS "${CMAKE_CURRENT_SOURCE_DIR}/protocols"
        REQUIRED)

    add_library(silenwm_common STATIC src/common/config.cpp src/common/logging.cpp src/common/settings.cpp src/common/terminal.cpp)
    target_include_directories(silenwm_common PUBLIC include)
    target_link_libraries(silenwm_common PUBLIC tomlplusplus::tomlplusplus silenwm_version
        PRIVATE Threads::Threads PkgConfig::XKBCOMMON
        PUBLIC PkgConfig::JSONCPP)
    target_compile_definitions(silenwm_common PRIVATE SILENWM_HAS_SHELL=$<BOOL:${SILENWM_BUILD_SHELL}>)
    target_compile_options(silenwm_common PRIVATE -Wall -Wextra)
endif()

if(SILENWM_BUILD_COMPOSITOR)
    pkg_check_modules(WLROOTS REQUIRED IMPORTED_TARGET "wlroots-0.20>=0.20")
    if(WLROOTS_VERSION VERSION_GREATER_EQUAL "0.21")
        message(FATAL_ERROR "SilenWM targets wlroots 0.20.x. Found ${WLROOTS_VERSION}.")
    endif()
    pkg_check_modules(WAYLAND_SERVER REQUIRED IMPORTED_TARGET wayland-server)
    pkg_check_modules(LIBINPUT REQUIRED IMPORTED_TARGET libinput)
    pkg_check_modules(PIXMAN REQUIRED IMPORTED_TARGET pixman-1)
    pkg_check_modules(DRM REQUIRED IMPORTED_TARGET libdrm)
    find_package(ZLIB REQUIRED)

    pkg_get_variable(WLROOTS_HAS_XWAYLAND wlroots-0.20 have_xwayland)
    if(WLROOTS_HAS_XWAYLAND STREQUAL "false")
        message(FATAL_ERROR "SilenWM requires wlroots built with XWayland support")
    endif()

    set(GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/generated")
    file(MAKE_DIRECTORY "${GEN_DIR}")

    # Keep C++-compatible copies in the build tree. These edits preserve the
    # wlroots C ABI and leave the installed headers untouched.
    find_path(WLR_INCLUDE_DIR wlr/types/wlr_scene.h
        HINTS ${WLROOTS_INCLUDE_DIRS} NO_DEFAULT_PATH REQUIRED)
    foreach(header IN ITEMS
            wlr/render/color.h
            wlr/types/wlr_scene.h
            wlr/types/wlr_layer_shell_v1.h
            wlr/xwayland/xwayland.h)
        set(source "${WLR_INCLUDE_DIR}/${header}")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
        file(READ "${source}" content)
        string(REGEX REPLACE "\\[static ([0-9]+)\\]" "[\\1]" content "${content}")
        string(REPLACE "char *namespace;" "char *namespace_;" content "${content}")
        string(REPLACE "char *class;" "char *class_;" content "${content}")
        file(CONFIGURE OUTPUT "${GEN_DIR}/${header}" CONTENT "${content}" @ONLY)
    endforeach()

    set(LAYER_SHELL_HEADER "${GEN_DIR}/wlr-layer-shell-unstable-v1-protocol.h")
    set(PROTOCOL_PATCH "${CMAKE_CURRENT_SOURCE_DIR}/cmake/patch-protocol-header.cmake")
    add_custom_command(
        OUTPUT "${LAYER_SHELL_HEADER}"
        COMMAND "${WAYLAND_SCANNER}" server-header "${LAYER_SHELL_XML}" "${LAYER_SHELL_HEADER}"
        COMMAND "${CMAKE_COMMAND}" "-DINPUT=${LAYER_SHELL_HEADER}" -P "${PROTOCOL_PATCH}"
        DEPENDS "${LAYER_SHELL_XML}" "${PROTOCOL_PATCH}"
        VERBATIM)

    add_library(silenwm_compositor_support STATIC
        src/core/ipc.cpp
        src/core/screenshot.cpp
        "${LAYER_SHELL_HEADER}")
    target_compile_definitions(silenwm_compositor_support PUBLIC WLR_USE_UNSTABLE
        SILENWM_WLROOTS_VERSION="${WLROOTS_VERSION}")
    target_compile_options(silenwm_compositor_support PRIVATE -Wall -Wextra)
    target_include_directories(silenwm_compositor_support PUBLIC "${GEN_DIR}")
    target_link_libraries(silenwm_compositor_support PUBLIC
        silenwm_common silenwm_tiling
        PkgConfig::WLROOTS PkgConfig::WAYLAND_SERVER PkgConfig::XKBCOMMON
        PkgConfig::LIBINPUT PkgConfig::PIXMAN PkgConfig::DRM PkgConfig::JSONCPP ZLIB::ZLIB)

    add_executable(silenwm src/main.cpp src/core/compositor.cpp)
    target_compile_options(silenwm PRIVATE -Wall -Wextra)
    target_link_libraries(silenwm PRIVATE silenwm_compositor_support)

    if(BUILD_TESTING)
        add_executable(silenwm-screenshot-test tests/screenshot.cpp src/core/screenshot.cpp)
        target_compile_definitions(silenwm-screenshot-test PRIVATE WLR_USE_UNSTABLE)
        target_include_directories(silenwm-screenshot-test PRIVATE "${GEN_DIR}" src/core)
        target_link_libraries(silenwm-screenshot-test PRIVATE PkgConfig::WLROOTS PkgConfig::WAYLAND_SERVER
            PkgConfig::PIXMAN PkgConfig::DRM ZLIB::ZLIB)
        add_test(NAME screenshot COMMAND silenwm-screenshot-test)

        pkg_check_modules(TEST_WAYLAND_CLIENT REQUIRED IMPORTED_TARGET wayland-client)
        pkg_get_variable(TEST_WAYLAND_PROTOCOLS wayland-protocols pkgdatadir)
        set(compositor_test_protocols)
        foreach(protocol IN ITEMS stable/xdg-shell/xdg-shell
                unstable/pointer-constraints/pointer-constraints-unstable-v1
                unstable/relative-pointer/relative-pointer-unstable-v1
                staging/ext-image-capture-source/ext-image-capture-source-v1
                staging/ext-image-copy-capture/ext-image-copy-capture-v1
                staging/ext-foreign-toplevel-list/ext-foreign-toplevel-list-v1)
            get_filename_component(name "${protocol}" NAME)
            set(xml "${TEST_WAYLAND_PROTOCOLS}/${protocol}.xml")
            if(NOT EXISTS "${xml}")
                message(FATAL_ERROR "The compositor tests require wayland-protocols with ${protocol}.xml")
            endif()
            add_custom_command(
                OUTPUT "${GEN_DIR}/${name}-client.h" "${GEN_DIR}/${name}-client.c"
                COMMAND "${WAYLAND_SCANNER}" client-header "${xml}" "${GEN_DIR}/${name}-client.h"
                COMMAND "${WAYLAND_SCANNER}" private-code "${xml}" "${GEN_DIR}/${name}-client.c"
                DEPENDS "${xml}" VERBATIM)
            list(APPEND compositor_test_protocols "${GEN_DIR}/${name}-client.h" "${GEN_DIR}/${name}-client.c")
        endforeach()
        add_executable(silenwm-compositor-test tests/compositor.cpp ${compositor_test_protocols})
        target_link_libraries(silenwm-compositor-test PRIVATE silenwm_compositor_support
            PkgConfig::TEST_WAYLAND_CLIENT)
        add_test(NAME compositor COMMAND silenwm-compositor-test)
        set_tests_properties(compositor PROPERTIES TIMEOUT 20)
    endif()

    install(TARGETS silenwm RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(FILES config/silenwm.toml DESTINATION ${CMAKE_INSTALL_DATADIR}/silenwm)
endif()

if(SILENWM_BUILD_SHELL)
    add_subdirectory(src/shell)
    add_subdirectory(src/panel)
    add_subdirectory(src/launcher)
    add_subdirectory(src/settings)
    if(BUILD_TESTING AND SILENWM_BUILD_COMPOSITOR)
        find_package(Python3 3.11 REQUIRED COMPONENTS Interpreter)
        add_executable(silenwm-settings-test tests/settings.cpp)
        target_link_libraries(silenwm-settings-test PRIVATE silenwm_shell)
        add_test(NAME settings COMMAND silenwm-settings-test)
        set_tests_properties(settings PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
        add_test(NAME installation COMMAND "${Python3_EXECUTABLE}"
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/installation.py"
            "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_BINARY_DIR}")
    endif()
    configure_file(scripts/silen-session "${CMAKE_CURRENT_BINARY_DIR}/silen-session" COPYONLY)
    configure_file(scripts/silen-autostart "${CMAKE_CURRENT_BINARY_DIR}/silen-autostart" COPYONLY)
    if(SILENWM_BUILD_COMPOSITOR)
        install(PROGRAMS scripts/silen-session scripts/silen-autostart DESTINATION ${CMAKE_INSTALL_BINDIR})
        install(FILES config/silenwm.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/wayland-sessions)
        install(FILES config/silenwm-portals.conf DESTINATION ${CMAKE_INSTALL_DATADIR}/xdg-desktop-portal)
        install(FILES config/silenwm-session.target DESTINATION lib/systemd/user)
        install(FILES README.md DESTINATION ${CMAKE_INSTALL_DOCDIR})
        install(FILES CHANGELOG.md RELEASE_NOTES.md BUG_AUDIT.md SETTINGS_AUDIT.md TEST_REPORT.md
            DESTINATION ${CMAKE_INSTALL_DOCDIR} OPTIONAL)
        install(DIRECTORY docs/ DESTINATION ${CMAKE_INSTALL_DOCDIR}/docs FILES_MATCHING PATTERN "*.md")
        install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DOCDIR} OPTIONAL)
    endif()
endif()

add_custom_target(uninstall
    COMMAND "${CMAKE_COMMAND}" "-DMANIFEST=${CMAKE_CURRENT_BINARY_DIR}/install_manifest.txt"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/uninstall.cmake"
    VERBATIM)
