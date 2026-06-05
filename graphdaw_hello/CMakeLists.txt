cmake_minimum_required(VERSION 3.24)

project(GraphDAWHello VERSION 0.1.0 LANGUAGES CXX)

add_executable(graphdaw_hello WIN32
    src/main.cpp
)

target_compile_features(graphdaw_hello PRIVATE cxx_std_20)

target_compile_definitions(graphdaw_hello PRIVATE
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
)

target_link_libraries(graphdaw_hello PRIVATE
    user32
    gdi32
    dwmapi
    winmm
)
