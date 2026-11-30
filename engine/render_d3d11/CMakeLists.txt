include(${PROJECT_SOURCE_DIR}/cmake/EmbedShaders.cmake)

add_library(ax_render_d3d11 STATIC
    src/D3D11Device.cpp
    src/D3D11ShaderCompiler.cpp
    src/EmbeddedShaderBlobs.cpp
)

target_include_directories(ax_render_d3d11 PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(ax_render_d3d11
    PUBLIC ax_render
)

# 构建期 fxc 预编译 HLSL → 内嵌 DXBC（见 cmake/EmbedShaders.cmake）。
ax_embed_shaders(ax_render_d3d11)

# Windows SDK 自带 D3D11/DXGI —— 直接链接系统库；
# d3dcompiler 仅在允许运行时编译回退时才链接。
target_link_libraries(ax_render_d3d11 PRIVATE
    d3d11
    dxgi
    dxguid
    uuid
    kernel32
)
if(AX_ENABLE_RUNTIME_SHADER_COMPILE)
    target_link_libraries(ax_render_d3d11 PRIVATE d3dcompiler)
endif()

target_compile_definitions(ax_render_d3d11 PRIVATE
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    AX_ENABLE_RUNTIME_SHADER_COMPILE=$<BOOL:${AX_ENABLE_RUNTIME_SHADER_COMPILE}>
)

ax_apply_warnings(ax_render_d3d11)
