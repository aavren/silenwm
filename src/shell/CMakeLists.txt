find_package(Qt6 REQUIRED COMPONENTS Gui Network DBus Widgets Concurrent GLOBAL)
pkg_check_modules(WAYLAND_CLIENT REQUIRED IMPORTED_TARGET wayland-client>=1.22)
pkg_get_variable(WAYLAND_PROTOCOLS_DIR wayland-protocols pkgdatadir)
find_file(XDG_SHELL_XML xdg-shell.xml
    HINTS "${WAYLAND_PROTOCOLS_DIR}/stable/xdg-shell"
    PATH_SUFFIXES share/wayland-protocols/stable/xdg-shell REQUIRED)
find_file(XDG_OUTPUT_XML xdg-output-unstable-v1.xml
    HINTS "${WAYLAND_PROTOCOLS_DIR}/unstable/xdg-output"
    PATH_SUFFIXES share/wayland-protocols/unstable/xdg-output REQUIRED)

set(layer_header "${CMAKE_CURRENT_BINARY_DIR}/layer-shell-client.h")
set(layer_code "${CMAKE_CURRENT_BINARY_DIR}/layer-shell-code.c")
set(xdg_code "${CMAKE_CURRENT_BINARY_DIR}/xdg-shell-code.c")
set(output_header "${CMAKE_CURRENT_BINARY_DIR}/xdg-output-client.h")
set(output_code "${CMAKE_CURRENT_BINARY_DIR}/xdg-output-code.c")
set(patch "${PROJECT_SOURCE_DIR}/cmake/patch-protocol-header.cmake")
add_custom_command(
    OUTPUT "${layer_header}" "${layer_code}"
    COMMAND "${WAYLAND_SCANNER}" client-header "${LAYER_SHELL_XML}" "${layer_header}"
    COMMAND "${CMAKE_COMMAND}" "-DINPUT=${layer_header}" -P "${patch}"
    COMMAND "${WAYLAND_SCANNER}" private-code "${LAYER_SHELL_XML}" "${layer_code}"
    DEPENDS "${LAYER_SHELL_XML}" "${patch}" VERBATIM)
add_custom_command(
    OUTPUT "${xdg_code}"
    COMMAND "${WAYLAND_SCANNER}" private-code "${XDG_SHELL_XML}" "${xdg_code}"
    DEPENDS "${XDG_SHELL_XML}" VERBATIM)
add_custom_command(
    OUTPUT "${output_header}" "${output_code}"
    COMMAND "${WAYLAND_SCANNER}" client-header "${XDG_OUTPUT_XML}" "${output_header}"
    COMMAND "${WAYLAND_SCANNER}" private-code "${XDG_OUTPUT_XML}" "${output_code}"
    DEPENDS "${XDG_OUTPUT_XML}" VERBATIM)

add_library(silenwm_shell STATIC layer_window.cpp applications.cpp theme.cpp menu.cpp ipc_client.cpp windows.cpp wallpaper.cpp network.cpp audio.cpp
    "${layer_header}" "${layer_code}" "${xdg_code}" "${output_header}" "${output_code}")
qt_add_resources(silenwm_shell silen_assets PREFIX /assets BASE "${PROJECT_SOURCE_DIR}/assets"
    FILES "${PROJECT_SOURCE_DIR}/assets/silen-settings.svg")
target_include_directories(silenwm_shell PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(silenwm_shell PUBLIC silenwm_common Qt6::Gui Qt6::Network
    PRIVATE Qt6::DBus PkgConfig::WAYLAND_CLIENT PkgConfig::XKBCOMMON)
target_compile_options(silenwm_shell PRIVATE -Wall -Wextra)

if(BUILD_TESTING)
    add_executable(silenwm-applications-test "${PROJECT_SOURCE_DIR}/tests/applications.cpp")
    target_link_libraries(silenwm-applications-test PRIVATE silenwm_shell)
    add_test(NAME applications COMMAND silenwm-applications-test)
    if(SILENWM_BUILD_COMPOSITOR)
        find_file(SCREENCOPY_XML wlr-screencopy-unstable-v1.xml
            HINTS "${WLR_PROTOCOLS_DIR}/unstable" REQUIRED)
        add_custom_command(OUTPUT screencopy-client.h screencopy-client.c
            COMMAND "${WAYLAND_SCANNER}" client-header "${SCREENCOPY_XML}" screencopy-client.h
            COMMAND "${WAYLAND_SCANNER}" private-code "${SCREENCOPY_XML}" screencopy-client.c
            DEPENDS "${SCREENCOPY_XML}" VERBATIM)
        add_executable(silenwm-screencopy-test "${PROJECT_SOURCE_DIR}/tests/screencopy.cpp"
            screencopy-client.h screencopy-client.c)
        target_include_directories(silenwm-screencopy-test PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
        target_link_libraries(silenwm-screencopy-test PRIVATE PkgConfig::WAYLAND_CLIENT)
        set_target_properties(silenwm-screencopy-test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")
    endif()
endif()
