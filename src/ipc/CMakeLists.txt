# IPC library
add_library(silenwm_ipc STATIC
    ipc_server.cpp
    ipc_client.cpp
    ipc_protocol.cpp
)

target_include_directories(silenwm_ipc PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/../include
)

target_link_libraries(silenwm_ipc PUBLIC
    silenwm_common
)

target_compile_features(silenwm_ipc PUBLIC cxx_std_23)