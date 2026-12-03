# 编辑器可执行体（M4）：SDL3 窗口 + ImGui docking + D3D11 视口。
# 由 STRINGRA_ENABLE_EDITOR 控制，且要求 PLATFORM 与 RENDER 均开启（Windows 默认）。

if(NOT TARGET imgui)
    message(FATAL_ERROR "stringra_editor requires the 'imgui' target (STRINGRA_ENABLE_EDITOR=ON)")
endif()

add_executable(stringra_editor
    src/main.cpp
    src/EditorApp.cpp
    src/panels/Panels.cpp
)

target_include_directories(stringra_editor PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

if(WIN32)
    # M10：内置应用图标与版本信息（无需外部资源）。
    target_sources(stringra_editor PRIVATE "${CMAKE_SOURCE_DIR}/assets/icon/stringra.rc")
endif()

target_link_libraries(stringra_editor PRIVATE
    stringra_editor_core
    stringra_platform
    stringra_render
    stringra_render_d3d11
    stringra_scene
    stringra_assets
    imgui
)

# M7：音频预览使用 stringra_audio（miniaudio），不再链接 winmm。

stringra_apply_warnings(stringra_editor)
stringra_apply_platform_definitions(stringra_editor)

set_target_properties(stringra_editor PROPERTIES
    VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
)
