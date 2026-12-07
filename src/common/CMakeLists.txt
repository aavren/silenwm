# Common utilities library
add_library(silenwm_common STATIC
    config.cpp
    logging.cpp
    raii_wrappers.cpp
    math.cpp
    string_utils.cpp
)

target_include_directories(silenwm_common PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/../include
    ${WLROOTS_INCLUDE_DIRS}
    ${WAYLAND_INCLUDE_DIRS}
    ${XKBCOMMON_INCLUDE_DIRS}
)

target_link_libraries(silenwm_common PUBLIC
    tomlplusplus::tomlplusplus
    ${WLROOTS_LIBRARIES}
    ${WAYLAND_LIBRARIES}
    ${XKBCOMMON_LIBRARIES}
)

target_compile_features(silenwm_common PUBLIC cxx_std_23)