# 独立 Player（M8，AC-01）：加载项目/场景并运行物理/音频/逻辑，无编辑器 UI。
# 与编辑器共用 editor_core 的 Project / PieController / GpuResourceCache / SceneDraw。

add_executable(stringra_player src/main.cpp)

if(WIN32)
    target_sources(stringra_player PRIVATE "${CMAKE_SOURCE_DIR}/assets/icon/stringra.rc")
endif()

target_link_libraries(stringra_player PRIVATE
    stringra_editor_core
    stringra_platform
    stringra_render
    stringra_render_d3d11
    stringra_scene
    stringra_assets
)

stringra_apply_warnings(stringra_player)
stringra_apply_platform_definitions(stringra_player)

set_target_properties(stringra_player PROPERTIES
    VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
)
