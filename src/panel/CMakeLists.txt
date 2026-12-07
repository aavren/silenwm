# Panel application
add_library(silenwm_panel_lib STATIC
    panel.cpp
    launcher_button.cpp
    workspace_indicator.cpp
    task_manager.cpp
    system_tray.cpp
    network_indicator.cpp
    audio_indicator.cpp
    battery_indicator.cpp
    clock.cpp
    notification_indicator.cpp
    power_menu.cpp
    ipc_client.cpp
)

add_executable(silen-panel
    main.cpp
)

target_link_libraries(silen-panel PRIVATE
    silenwm_panel_lib
    silenwm_ipc
    silenwm_common
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Svg
    Qt6::WaylandClient
)

target_include_directories(silen-panel PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/../include
)

target_compile_features(silen-panel PRIVATE cxx_std_23)

# Enable Qt MOC
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)