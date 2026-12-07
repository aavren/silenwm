add_library(silenwm_panel_model STATIC model.cpp)
target_link_libraries(silenwm_panel_model PUBLIC silenwm_shell)
target_compile_options(silenwm_panel_model PRIVATE -Wall -Wextra)

add_executable(silen-panel main.cpp background.cpp notifications.cpp notifications.hpp panel.cpp dock.cpp status.cpp tray.cpp system_menus.cpp
    "${PROJECT_SOURCE_DIR}/include/silenwm/panel/status.hpp"
    "${PROJECT_SOURCE_DIR}/include/silenwm/panel/tray.hpp")
set_target_properties(silen-panel PROPERTIES AUTOMOC ON RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}")
target_link_libraries(silen-panel PRIVATE silenwm_panel_model Qt6::DBus Qt6::Concurrent)
target_compile_options(silen-panel PRIVATE -Wall -Wextra)
install(TARGETS silen-panel RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

if(BUILD_TESTING)
    add_executable(silenwm-panel-test "${PROJECT_SOURCE_DIR}/tests/panel.cpp")
    target_link_libraries(silenwm-panel-test PRIVATE silenwm_panel_model)
    add_test(NAME panel-model COMMAND silenwm-panel-test)
endif()
