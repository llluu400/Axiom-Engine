#pragma once

#include "ax/render/ShaderBlob.h"

// 内置着色器入口：DXBC 由构建期 fxc 预编译并内嵌（见 cmake/EmbedShaders.cmake）；
// 同时保留 HLSL 源码，供 Debug 构建的运行时编译回退使用。

namespace ax::render_d3d11::shaders {

// 预编译 DXBC 视图（构建期生成，非空）。
ax::render::ShaderBlobView BlinnPhongVS();
ax::render::ShaderBlobView BlinnPhongPS();
ax::render::ShaderBlobView OutlineVS();
ax::render::ShaderBlobView OutlinePS();

// 运行时编译源码；构建期关闭运行时编译（AX_ENABLE_RUNTIME_SHADER_COMPILE=OFF）时返回 ""。
const char* BlinnPhongVSSource();
const char* BlinnPhongPSSource();
const char* OutlineVSSource();
const char* OutlinePSSource();

} // namespace ax::render_d3d11::shaders
