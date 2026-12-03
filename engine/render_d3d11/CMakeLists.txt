add_library(stringra_render_d3d11 STATIC
    src/D3D11Device.cpp
    src/D3D11ShaderCompiler.cpp
)

target_include_directories(stringra_render_d3d11 PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/include
)

target_link_libraries(stringra_render_d3d11
    PUBLIC stringra_render
)

# Windows SDK 自带 D3D11/DXGI/D3DCompiler —— 直接链接系统库
target_link_libraries(stringra_render_d3d11 PRIVATE
    d3d11
    dxgi
    d3dcompiler
    dxguid
    uuid
    kernel32
)

target_compile_definitions(stringra_render_d3d11 PRIVATE
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
)

stringra_apply_warnings(stringra_render_d3d11)
