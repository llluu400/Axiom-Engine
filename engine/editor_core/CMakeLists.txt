# 编辑器核心（无 ImGui）：选择集 / 相机控制器 / 项目 / Console 收集 / 布局路径。
# 依赖 stringra_render 仅为内置网格生成；不依赖 stringra_platform 与 ImGui（文档 16.1）。

add_library(stringra_editor_core STATIC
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

target_include_directories(stringra_editor_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# nlohmann/json 属第三方，按 SYSTEM 引入避免 -Werror 扫到其内部告警。
target_include_directories(stringra_editor_core SYSTEM PRIVATE
    $<TARGET_PROPERTY:nlohmann_json::nlohmann_json,INTERFACE_INCLUDE_DIRECTORIES>
)

target_link_libraries(stringra_editor_core
    PUBLIC
        stringra_core
        stringra_math
        stringra_scene
        stringra_render
        stringra_assets
        nlohmann_json::nlohmann_json
)

stringra_apply_warnings(stringra_editor_core)
stringra_apply_platform_definitions(stringra_editor_core)

if(STRINGRA_ENABLE_PHYSICS)
    target_link_libraries(stringra_editor_core PUBLIC stringra_physics)
endif()
if(STRINGRA_ENABLE_AUDIO)
    target_link_libraries(stringra_editor_core PUBLIC stringra_audio)
endif()
if(STRINGRA_ENABLE_LOGIC)
    target_link_libraries(stringra_editor_core PUBLIC stringra_logic)
endif()
if(STRINGRA_ENABLE_NET)
    target_link_libraries(stringra_editor_core PUBLIC stringra_net)
endif()
