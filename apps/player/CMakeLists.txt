# 独立 Player（M8，AC-01）：加载项目/场景并运行物理/音频/逻辑，无编辑器 UI。
# 与编辑器共用 editor_core 的 Project / PieController / GpuResourceCache / SceneDraw。

add_executable(axiom_player src/main.cpp)

if(WIN32)
    target_sources(axiom_player PRIVATE "${CMAKE_SOURCE_DIR}/assets/icon/axiom.rc")
endif()

target_link_libraries(axiom_player PRIVATE
    ax_editor_core
    ax_platform
    ax_render
    ax_render_d3d11
    ax_scene
    ax_assets
)

ax_apply_warnings(axiom_player)
ax_apply_platform_definitions(axiom_player)

set_target_properties(axiom_player PROPERTIES
    VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
)
