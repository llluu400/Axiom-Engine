add_library(stringra_render_d3d11 STATIC
    src/D3D11Device.cpp
    src/D3D11ShaderCompiler.cpp
    src/EmbeddedShaderBlobs.cpp
)

target_include_directories(stringra_render_d3d11 PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(stringra_render_d3d11
    PUBLIC stringra_render
)

# Windows SDK 自带 D3D11/DXGI —— 直接链接系统库。
# d3dcompiler 仅在允许运行期编译时链接，Release 不依赖 d3dcompiler_47.dll。
target_link_libraries(stringra_render_d3d11 PRIVATE
    d3d11
    dxgi
    dxguid
    uuid
    kernel32
)

if(STRINGRA_ENABLE_RUNTIME_SHADER_COMPILE)
    target_link_libraries(stringra_render_d3d11 PRIVATE d3dcompiler)
endif()

# 构建期 fxc 预编译 + 内嵌 DXBC。
include(${CMAKE_SOURCE_DIR}/cmake/EmbedShaders.cmake)
stringra_embed_shaders(stringra_render_d3d11)

target_compile_definitions(stringra_render_d3d11 PRIVATE
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    STRINGRA_ENABLE_RUNTIME_SHADER_COMPILE=$<BOOL:${STRINGRA_ENABLE_RUNTIME_SHADER_COMPILE}>
)

stringra_apply_warnings(stringra_render_d3d11)
