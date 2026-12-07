add_executable(silen-settings main.cpp settings_window.cpp desktop_pages.cpp hardware_pages.cpp window_rules.cpp wallpaper_picker.cpp service_pages.cpp bluetooth.cpp about.cpp)
set_target_properties(silen-settings PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")
target_link_libraries(silen-settings PRIVATE silenwm_shell
    Qt6::Widgets Qt6::Concurrent Qt6::DBus)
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
