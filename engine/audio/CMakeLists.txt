add_library(ax_audio STATIC
    src/AudioSystem.cpp
)

target_include_directories(ax_audio PUBLIC include)
target_link_libraries(ax_audio PUBLIC ax_core ax_math ax_scene)
target_link_libraries(ax_audio PRIVATE ax_miniaudio)

find_package(Threads REQUIRED)
target_link_libraries(ax_audio PRIVATE Threads::Threads ${CMAKE_DL_LIBS} m)

target_compile_definitions(ax_audio PUBLIC AX_AUDIO_AVAILABLE=1)
