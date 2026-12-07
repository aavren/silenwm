# Core compositor library
add_library(silenwm_core STATIC
    compositor.cpp
    output.cpp
    seat.cpp
    keyboard.cpp
    pointer.cpp
    cursor.cpp
    window.cpp
    workspace.cpp
    layout_engine.cpp
    xdg_shell.cpp
    layer_shell.cpp
    data_device.cpp
    idle.cpp
    xwayland.cpp
    foreign_toplevel.cpp
    screencopy.cpp
    pointer_constraints.cpp
    input_method.cpp
    xdg_decoration.cpp
    xdg_activation.cpp
    scene.cpp
    renderer.cpp
)

target_include_directories(silenwm_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/../include
)

target_link_libraries(silenwm_core PUBLIC
    silenwm_common
    ${WLROOTS_LIBRARIES}
    ${WAYLAND_LIBRARIES}
    ${XKBCOMMON_LIBRARIES}
    ${PIXMAN_LIBRARIES}
)

target_compile_features(silenwm_core PUBLIC cxx_std_23)