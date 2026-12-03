add_library(stringra_platform STATIC
    src/sdl3/DynamicLibrarySDL3.cpp
    src/sdl3/InputSDL3.cpp
    src/sdl3/PlatformSDL3.cpp
    src/sdl3/ProcessSDL3.cpp
    src/sdl3/WindowSDL3.cpp
)

target_include_directories(stringra_platform PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(stringra_platform PUBLIC stringra_core)
stringra_link_sdl3(stringra_platform)

# FatalError.h 的 MessageBoxW 需要 user32。
if(WIN32)
    target_link_libraries(stringra_platform PUBLIC user32)
endif()

stringra_apply_warnings(stringra_platform)
stringra_apply_platform_definitions(stringra_platform)
