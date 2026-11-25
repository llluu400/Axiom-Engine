# 编辑器核心（无 ImGui）：选择集 / 相机控制器 / 项目 / Console 收集 / 布局路径。
# 依赖 ax_render 仅为内置网格生成；不依赖 ax_platform 与 ImGui（文档 16.1）。

add_library(ax_editor_core STATIC
    src/EditorCameraController.cpp
    src/Project.cpp
    src/ConsoleLogSink.cpp
    src/BuiltinAssets.cpp
    src/Picking.cpp
    src/CommandStack.cpp
    src/EditorCommands.cpp
    src/PieController.cpp
    src/Gizmo.cpp
    src/GpuResourceCache.cpp
    src/SceneDraw.cpp
)

target_include_directories(ax_editor_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# nlohmann/json 属第三方，按 SYSTEM 引入避免 -Werror 扫到其内部告警。
target_include_directories(ax_editor_core SYSTEM PRIVATE
    $<TARGET_PROPERTY:nlohmann_json::nlohmann_json,INTERFACE_INCLUDE_DIRECTORIES>
)

target_link_libraries(ax_editor_core
    PUBLIC
        ax_core
        ax_math
        ax_scene
        ax_render
        ax_assets
        nlohmann_json::nlohmann_json
)

ax_apply_warnings(ax_editor_core)
ax_apply_platform_definitions(ax_editor_core)

if(AX_ENABLE_PHYSICS)
    target_link_libraries(ax_editor_core PUBLIC ax_physics)
endif()
if(AX_ENABLE_AUDIO)
    target_link_libraries(ax_editor_core PUBLIC ax_audio)
endif()
if(AX_ENABLE_LOGIC)
    target_link_libraries(ax_editor_core PUBLIC ax_logic)
endif()
if(AX_ENABLE_NET)
    target_link_libraries(ax_editor_core PUBLIC ax_net)
endif()
