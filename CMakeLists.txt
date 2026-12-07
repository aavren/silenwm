cmake_minimum_required(VERSION 3.25)
project(silenwm VERSION 0.2.0 LANGUAGES CXX
    DESCRIPTION "SilenWM - A tiling-first Wayland desktop")

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

include(GNUInstallDirs)
include(CTest)
find_package(PkgConfig REQUIRED)
pkg_check_modules(JSONCPP REQUIRED IMPORTED_TARGET jsoncpp)

option(SILENWM_BUILD_COMPOSITOR "Build the wlroots compositor" ON)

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
target_link_libraries(silenctl PRIVATE PkgConfig::JSONCPP)
target_compile_options(silenctl PRIVATE -Wall -Wextra)
install(TARGETS silenctl RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

if(SILENWM_BUILD_COMPOSITOR)
    find_package(Threads REQUIRED)
    find_package(tomlplusplus REQUIRED)
    find_program(WAYLAND_SCANNER wayland-scanner REQUIRED)

    pkg_check_modules(WLROOTS REQUIRED IMPORTED_TARGET wlroots-0.20)
    pkg_check_modules(WAYLAND_SERVER REQUIRED IMPORTED_TARGET wayland-server)
    pkg_check_modules(XKBCOMMON REQUIRED IMPORTED_TARGET xkbcommon)
    pkg_check_modules(LIBINPUT REQUIRED IMPORTED_TARGET libinput)
    pkg_check_modules(PIXMAN REQUIRED IMPORTED_TARGET pixman-1)

    pkg_get_variable(WLROOTS_HAS_XWAYLAND wlroots-0.20 have_xwayland)
    if(WLROOTS_HAS_XWAYLAND STREQUAL "false")
        message(FATAL_ERROR "SilenWM requires wlroots built with XWayland support")
    endif()

    pkg_get_variable(WLR_PROTOCOLS_DIR wlr-protocols pkgdatadir)
    find_file(LAYER_SHELL_XML wlr-layer-shell-unstable-v1.xml
        HINTS "${WLR_PROTOCOLS_DIR}/unstable"
        PATH_SUFFIXES share/wlr-protocols/unstable
        REQUIRED)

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

    add_library(silenwm_common STATIC src/common/config.cpp src/common/logging.cpp)
    target_include_directories(silenwm_common PUBLIC include)
    target_link_libraries(silenwm_common PUBLIC tomlplusplus::tomlplusplus
        PRIVATE Threads::Threads)
    target_compile_options(silenwm_common PRIVATE -Wall -Wextra)

    add_executable(silenwm
        src/main.cpp
        src/core/compositor.cpp
        src/core/ipc.cpp
        "${LAYER_SHELL_HEADER}")
    target_compile_definitions(silenwm PRIVATE WLR_USE_UNSTABLE)
    target_compile_options(silenwm PRIVATE -Wall -Wextra -Wno-unused-parameter)
    target_include_directories(silenwm PRIVATE "${GEN_DIR}")
    target_link_libraries(silenwm PRIVATE
        silenwm_common silenwm_tiling
        PkgConfig::WLROOTS PkgConfig::WAYLAND_SERVER PkgConfig::XKBCOMMON
        PkgConfig::LIBINPUT PkgConfig::PIXMAN PkgConfig::JSONCPP)

    install(TARGETS silenwm RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(FILES config/silenwm.toml DESTINATION ${CMAKE_INSTALL_DATADIR}/silenwm)
    install(FILES config/silenwm.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/wayland-sessions)
endif()

add_custom_target(uninstall
    COMMAND "${CMAKE_COMMAND}" "-DMANIFEST=${CMAKE_CURRENT_BINARY_DIR}/install_manifest.txt"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/uninstall.cmake"
    VERBATIM)
