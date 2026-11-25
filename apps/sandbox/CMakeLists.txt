add_executable(sandbox src/main.cpp)

target_link_libraries(sandbox PRIVATE
    ax_core
    ax_platform
    ax_render
    ax_render_d3d11
)

ax_apply_warnings(sandbox)
ax_apply_platform_definitions(sandbox)
