cmake_minimum_required(VERSION 3.20)
project(sample_game_module LANGUAGES CXX)

# 独立构建的逻辑模块：只依赖引擎的 C ABI 头文件。
add_library(sample_game_module SHARED sample_game_module.cpp)

target_include_directories(sample_game_module PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/../../../../engine/logic/include")

set_target_properties(sample_game_module PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
    LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}")
