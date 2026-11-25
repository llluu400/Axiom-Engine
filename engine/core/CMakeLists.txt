add_library(ax_core STATIC
    src/FrameArena.cpp
    src/Log.cpp
    src/Path.cpp
    src/Time.cpp
    src/Uuid.cpp
)

target_include_directories(ax_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# Log.h 公开包含 spdlog 的 fmt 头，因此依赖必须是 PUBLIC。
target_link_libraries(ax_core PUBLIC spdlog::spdlog)

ax_apply_warnings(ax_core)
ax_apply_platform_definitions(ax_core)
