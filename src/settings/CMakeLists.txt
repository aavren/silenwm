pkg_check_modules(GIO REQUIRED IMPORTED_TARGET gio-2.0)
add_library(silenwm_settings_ui STATIC settings_window.cpp desktop_pages.cpp hardware_pages.cpp
    window_rules.cpp wallpaper_picker.cpp service_pages.cpp bluetooth.cpp about.cpp default_apps.cpp)
target_include_directories(silenwm_settings_ui PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(silenwm_settings_ui PUBLIC silenwm_shell Qt6::Widgets
    PRIVATE Qt6::Concurrent Qt6::DBus PkgConfig::GIO)
target_compile_options(silenwm_settings_ui PRIVATE -Wall -Wextra)
add_executable(silen-settings main.cpp)
set_target_properties(silen-settings PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")
target_link_libraries(silen-settings PRIVATE silenwm_settings_ui)
target_compile_options(silen-settings PRIVATE -Wall -Wextra)
install(TARGETS silen-settings RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES "${PROJECT_SOURCE_DIR}/config/silen-settings.desktop"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/applications")
install(FILES "${PROJECT_SOURCE_DIR}/assets/silen-settings.svg"
    DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps")
configure_file("${PROJECT_SOURCE_DIR}/config/silen-settings.desktop"
    "${PROJECT_BINARY_DIR}/share/applications/silen-settings.desktop" COPYONLY)
configure_file("${PROJECT_SOURCE_DIR}/assets/silen-settings.svg"
    "${PROJECT_BINARY_DIR}/share/icons/hicolor/scalable/apps/silen-settings.svg" COPYONLY)
if(BUILD_TESTING AND SILENWM_BUILD_COMPOSITOR)
    add_executable(silenwm-settings-ui-test "${PROJECT_SOURCE_DIR}/tests/settings-ui.cpp")
    target_link_libraries(silenwm-settings-ui-test PRIVATE silenwm_settings_ui)
    set_target_properties(silenwm-settings-ui-test PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")
endif()
