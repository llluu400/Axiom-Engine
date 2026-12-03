add_library(stringra_audio STATIC
    src/AudioSystem.cpp
)

target_include_directories(stringra_audio PUBLIC include)
target_link_libraries(stringra_audio PUBLIC stringra_core stringra_math stringra_scene)
target_link_libraries(stringra_audio PRIVATE stringra_miniaudio)

find_package(Threads REQUIRED)
target_link_libraries(stringra_audio PRIVATE Threads::Threads ${CMAKE_DL_LIBS} m)

target_compile_definitions(stringra_audio PUBLIC STRINGRA_AUDIO_AVAILABLE=1)
