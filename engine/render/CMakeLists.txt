add_library(stringra_render STATIC
    src/Camera.cpp
    src/Mesh.cpp
    src/SceneRenderer.cpp
)

target_include_directories(stringra_render PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(stringra_render
    PUBLIC  stringra_core
    PUBLIC  stringra_math
)

stringra_apply_warnings(stringra_render)
