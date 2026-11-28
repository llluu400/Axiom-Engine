add_library(ax_platform STATIC
    src/sdl3/DynamicLibrarySDL3.cpp
    src/sdl3/InputSDL3.cpp
    src/sdl3/PlatformSDL3.cpp
    src/sdl3/ProcessSDL3.cpp
    src/sdl3/WindowSDL3.cpp
)

target_include_directories(ax_platform PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(ax_platform PUBLIC ax_core)
ax_link_sdl3(ax_platform)

# A4：启动失败提示使用 MessageBoxW（user32）。
if(WIN32)
    target_link_libraries(ax_platform PUBLIC user32)
endif()

ax_apply_warnings(ax_platform)
ax_apply_platform_definitions(ax_platform)
