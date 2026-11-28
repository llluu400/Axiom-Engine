#pragma once

#include "ax/render/ShaderBlob.h"

// 内置着色器（A1）。
// - 发布构建（AX_ENABLE_RUNTIME_SHADER_COMPILE=OFF）：只使用构建期 fxc 编译的
//   DXBC，不调用 D3DCompile，因此不依赖 d3dcompiler_47.dll。
// - 开发构建（=ON）：额外内嵌 HLSL 原文，便于定位编译错误；字节码仍作为兜底。
namespace ax::render_d3d11::shaders {

[[nodiscard]] ax::render::ShaderBlobView BlinnPhongVS();
[[nodiscard]] ax::render::ShaderBlobView BlinnPhongPS();
[[nodiscard]] ax::render::ShaderBlobView OutlineVS();
[[nodiscard]] ax::render::ShaderBlobView OutlinePS();

// 未启用运行时编译时返回空字符串（""），调用方可安全传入 ShaderDesc::source。
[[nodiscard]] const char* BlinnPhongVSSource();
[[nodiscard]] const char* BlinnPhongPSSource();
[[nodiscard]] const char* OutlineVSSource();
[[nodiscard]] const char* OutlinePSSource();

} // namespace ax::render_d3d11::shaders
