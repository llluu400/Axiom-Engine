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

# ---------------------------------------------------------------------------
# A1：构建期用 fxc 把 HLSL 编译为 DXBC 并内嵌。
# 发布构建不再调用 D3DCompile，也就不依赖 d3dcompiler_47.dll。
# ---------------------------------------------------------------------------
set(_ax_shader_dir      "${CMAKE_CURRENT_SOURCE_DIR}/src/shaders")
set(_ax_shader_gen_dir  "${CMAKE_CURRENT_BINARY_DIR}/generated")
set(_ax_shader_bytecode "${_ax_shader_gen_dir}/EmbeddedShaderBytecode.inl")
set(_ax_shader_sources  "${_ax_shader_gen_dir}/EmbeddedShaderSources.inl")
set(_ax_shader_inputs
    "${_ax_shader_dir}/BlinnPhong.vs.hlsl"
    "${_ax_shader_dir}/BlinnPhong.ps.hlsl"
    "${_ax_shader_dir}/Outline.vs.hlsl"
    "${_ax_shader_dir}/Outline.ps.hlsl"
)

if(NOT AX_FXC_EXECUTABLE)
    find_program(AX_FXC_EXECUTABLE NAMES fxc fxc.exe
        HINTS
            "$ENV{WindowsSdkVerBinPath}"
            "$ENV{WindowsSdkDir}bin/$ENV{WindowsSDKVersion}x64"
        DOC "fxc.exe（Windows SDK）路径"
    )
endif()
if(NOT AX_FXC_EXECUTABLE)
    message(FATAL_ERROR
        "未找到 fxc.exe。Axiom 发布构建需要 Windows SDK（D3D 着色器编译器）。\n"
        "请在 VS 开发者命令行中构建，或显式指定：-DAX_FXC_EXECUTABLE=<path/to/fxc.exe>")
endif()
message(STATUS "Axiom: fxc = ${AX_FXC_EXECUTABLE}")

add_custom_command(
    OUTPUT "${_ax_shader_bytecode}" "${_ax_shader_sources}"
    COMMAND ${CMAKE_COMMAND}
            "-DAX_FXC=${AX_FXC_EXECUTABLE}"
            "-DAX_SHADER_DIR=${_ax_shader_dir}"
            "-DAX_GEN_DIR=${_ax_shader_gen_dir}"
            -P "${CMAKE_SOURCE_DIR}/cmake/EmbedShaders.cmake"
    DEPENDS "${CMAKE_SOURCE_DIR}/cmake/EmbedShaders.cmake" ${_ax_shader_inputs}
    COMMENT "Axiom: 预编译着色器 → 内嵌 DXBC"
    VERBATIM
)

set_source_files_properties("${_ax_shader_bytecode}" "${_ax_shader_sources}"
    PROPERTIES GENERATED TRUE HEADER_FILE_ONLY TRUE)
target_sources(ax_render_d3d11 PRIVATE "${_ax_shader_bytecode}" "${_ax_shader_sources}")
target_include_directories(ax_render_d3d11 PRIVATE "${_ax_shader_gen_dir}")

# 运行时编译开关需要传递给应用层（决定是否传入 HLSL 源码）。
target_compile_definitions(ax_render_d3d11 PUBLIC
    AX_ENABLE_RUNTIME_SHADER_COMPILE=$<BOOL:${AX_ENABLE_RUNTIME_SHADER_COMPILE}>)

# Windows SDK 自带 D3D11/DXGI —— 直接链接系统库
target_link_libraries(ax_render_d3d11 PRIVATE
    d3d11
    dxgi
    dxguid
    uuid
    kernel32
)

# 仅在开启运行时编译时才引入 d3dcompiler（否则发布包无该 DLL 依赖）。
if(AX_ENABLE_RUNTIME_SHADER_COMPILE)
    target_link_libraries(ax_render_d3d11 PRIVATE d3dcompiler)
endif()

target_compile_definitions(ax_render_d3d11 PRIVATE
    UNICODE
    _UNICODE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
)

ax_apply_warnings(ax_render_d3d11)
