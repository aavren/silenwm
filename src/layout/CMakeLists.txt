# Layout library
add_library(silenwm_layout STATIC
    layout_engine.cpp
    master_stack.cpp
    grid.cpp
    spiral.cpp
    dwindle.cpp
    monocle.cpp
    floating.cpp
)

target_include_directories(silenwm_layout PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/../include
)

target_link_libraries(silenwm_layout PUBLIC
    silenwm_common
)

target_compile_features(silenwm_layout PUBLIC cxx_std_23)