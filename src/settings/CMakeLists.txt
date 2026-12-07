# Settings application
add_library(silenwm_settings_lib STATIC
    settings_window.cpp
    appearance_page.cpp
    displays_page.cpp
    keyboard_page.cpp
    mouse_page.cpp
    workspaces_page.cpp
    window_management_page.cpp
    panel_page.cpp
    sound_page.cpp
    network_page.cpp
    system_page.cpp
    config_manager.cpp
)

add_executable(silen-settings
    main.cpp
)

target_link_libraries(silen-settings PRIVATE
    silenwm_settings_lib
    silenwm_ipc
    silenwm_common
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Svg
    Qt6::WaylandClient
)

target_include_directories(silen-settings PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../include
)

target_compile_features(silen-settings PRIVATE cxx_std_23)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)