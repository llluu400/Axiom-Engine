#pragma once

// 构建期由 fxc 预编译的内嵌着色器（DXBC）。
// 运行期编译仅在 STRINGRA_ENABLE_RUNTIME_SHADER_COMPILE=ON 时可用；
// 关闭时 *Source() 返回空字符串。

#include "stringra/render/ShaderBlob.h"

namespace stringra::render_d3d11::shaders {

stringra::render::ShaderBlobView BlinnPhongVS();
stringra::render::ShaderBlobView BlinnPhongPS();
stringra::render::ShaderBlobView OutlineVS();
stringra::render::ShaderBlobView OutlinePS();

const char* BlinnPhongVSSource();
const char* BlinnPhongPSSource();
const char* OutlineVSSource();
const char* OutlinePSSource();

} // namespace stringra::render_d3d11::shaders
