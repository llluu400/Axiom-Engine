add_library(stringra_core STATIC
    src/FrameArena.cpp
    src/Log.cpp
    src/Path.cpp
    src/Time.cpp
    src/Uuid.cpp
)

target_include_directories(stringra_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# Log.h 公开包含 spdlog 的 fmt 头，因此依赖必须是 PUBLIC。
target_link_libraries(stringra_core PUBLIC spdlog::spdlog)

stringra_apply_warnings(stringra_core)
stringra_apply_platform_definitions(stringra_core)
