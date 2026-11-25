# 编辑器可执行体（M4）：SDL3 窗口 + ImGui docking + D3D11 视口。
# 由 AX_ENABLE_EDITOR 控制，且要求 PLATFORM 与 RENDER 均开启（Windows 默认）。

if(NOT TARGET imgui)
    message(FATAL_ERROR "axiom_editor requires the 'imgui' target (AX_ENABLE_EDITOR=ON)")
endif()

add_executable(axiom_editor
    src/main.cpp
    src/EditorApp.cpp
    src/panels/Panels.cpp
)

target_include_directories(axiom_editor PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

if(WIN32)
    # M10：内置应用图标与版本信息（无需外部资源）。
    target_sources(axiom_editor PRIVATE "${CMAKE_SOURCE_DIR}/assets/icon/axiom.rc")
endif()

target_link_libraries(axiom_editor PRIVATE
    ax_editor_core
    ax_platform
    ax_render
    ax_render_d3d11
    ax_scene
    ax_assets
    imgui
)

# M7：音频预览使用 ax_audio（miniaudio），不再链接 winmm。

ax_apply_warnings(axiom_editor)
ax_apply_platform_definitions(axiom_editor)

set_target_properties(axiom_editor PROPERTIES
    VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_SOURCE_DIR}"
)
