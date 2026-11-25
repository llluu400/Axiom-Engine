add_library(ax_render STATIC
    src/Camera.cpp
    src/Mesh.cpp
    src/SceneRenderer.cpp
)

target_include_directories(ax_render PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(ax_render
    PUBLIC  ax_core
    PUBLIC  ax_math
)

ax_apply_warnings(ax_render)
