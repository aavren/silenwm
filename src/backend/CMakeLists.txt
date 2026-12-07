# Backend library
add_library(silenwm_backend STATIC
    backend.cpp
    drm_backend.cpp
    wayland_backend.cpp
    session.cpp
    udev.cpp
)

target_include_directories(silenwm_backend PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/../include
)

target_link_libraries(silenwm_backend PUBLIC
    silenwm_common
    ${WLROOTS_LIBRARIES}
    ${WAYLAND_LIBRARIES}
    ${DRM_LIBRARIES}
    ${GBM_LIBRARIES}
    ${LIBINPUT_LIBRARIES}
    ${SYSTEMD_LIBRARIES}
)

target_compile_features(silenwm_backend PUBLIC cxx_std_23)