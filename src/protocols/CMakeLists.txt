# Protocols library - Wayland protocol implementations
add_library(silenwm_protocols STATIC
    xdg_shell_protocol.cpp
    layer_shell_protocol.cpp
    data_device_protocol.cpp
    idle_protocol.cpp
    xwayland_protocol.cpp
    foreign_toplevel_protocol.cpp
    screencopy_protocol.cpp
    pointer_constraints_protocol.cpp
    input_method_protocol.cpp
    xdg_decoration_protocol.cpp
    xdg_activation_protocol.cpp
    relative_pointer_protocol.cpp
    presentation_protocol.cpp
    primary_selection_protocol.cpp
    gtk_primary_selection_protocol.cpp
    text_input_protocol.cpp
    cursor_shape_protocol.cpp
    fractional_scale_protocol.cpp
    viewporter_protocol.cpp
    single_pixel_buffer_protocol.cpp
    linux_dmabuf_protocol.cpp
    security_context_protocol.cpp
)

target_include_directories(silenwm_protocols PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/../include
)

target_link_libraries(silenwm_protocols PUBLIC
    silenwm_common
    ${WLROOTS_LIBRARIES}
    ${WAYLAND_LIBRARIES}
)

target_compile_features(silenwm_protocols PUBLIC cxx_std_23)