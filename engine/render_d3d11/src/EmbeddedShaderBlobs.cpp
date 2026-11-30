#include "ax/render_d3d11/EmbeddedShaders.h"

namespace ax::render_d3d11::shaders {

namespace {

// 构建期 fxc 生成的 DXBC 数组：kBlinnPhongVS / kBlinnPhongPS / kOutlineVS / kOutlinePS
#include "EmbeddedShaderBytecode.inl"

// 运行时编译回退用的 HLSL 源码；仅在允许运行时编译时生成。
#if defined(AX_ENABLE_RUNTIME_SHADER_COMPILE) && AX_ENABLE_RUNTIME_SHADER_COMPILE
#include "EmbeddedShaderSources.inl"
#endif

} // namespace

ax::render::ShaderBlobView BlinnPhongVS() {
    return {kBlinnPhongVS, sizeof(kBlinnPhongVS)};
}
ax::render::ShaderBlobView BlinnPhongPS() {
    return {kBlinnPhongPS, sizeof(kBlinnPhongPS)};
}
ax::render::ShaderBlobView OutlineVS() {
    return {kOutlineVS, sizeof(kOutlineVS)};
}
ax::render::ShaderBlobView OutlinePS() {
    return {kOutlinePS, sizeof(kOutlinePS)};
}

#if defined(AX_ENABLE_RUNTIME_SHADER_COMPILE) && AX_ENABLE_RUNTIME_SHADER_COMPILE
const char* BlinnPhongVSSource() { return kBlinnPhongVSSource; }
const char* BlinnPhongPSSource() { return kBlinnPhongPSSource; }
const char* OutlineVSSource() { return kOutlineVSSource; }
const char* OutlinePSSource() { return kOutlinePSSource; }
#else
const char* BlinnPhongVSSource() { return ""; }
const char* BlinnPhongPSSource() { return ""; }
const char* OutlineVSSource() { return ""; }
const char* OutlinePSSource() { return ""; }
#endif

} // namespace ax::render_d3d11::shaders
