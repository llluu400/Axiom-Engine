// 内嵌着色器实现：DXBC 字节码始终内嵌；HLSL 源码仅在允许运行期编译时内嵌。
#include "stringra/render_d3d11/EmbeddedShaders.h"

namespace stringra::render_d3d11::shaders {

namespace {

// 构建期由 cmake/EmbedShaders.cmake 生成的 DXBC 数组。
#include "EmbeddedShaderBytecode.inl"

// 仅在允许运行期编译时内嵌 HLSL 源码。
#if defined(STRINGRA_ENABLE_RUNTIME_SHADER_COMPILE) && STRINGRA_ENABLE_RUNTIME_SHADER_COMPILE
#include "EmbeddedShaderSources.inl"
#endif

} // namespace

stringra::render::ShaderBlobView BlinnPhongVS() {
    return {kBlinnPhongVS, sizeof(kBlinnPhongVS)};
}

stringra::render::ShaderBlobView BlinnPhongPS() {
    return {kBlinnPhongPS, sizeof(kBlinnPhongPS)};
}

stringra::render::ShaderBlobView OutlineVS() {
    return {kOutlineVS, sizeof(kOutlineVS)};
}

stringra::render::ShaderBlobView OutlinePS() {
    return {kOutlinePS, sizeof(kOutlinePS)};
}

#if defined(STRINGRA_ENABLE_RUNTIME_SHADER_COMPILE) && STRINGRA_ENABLE_RUNTIME_SHADER_COMPILE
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

} // namespace stringra::render_d3d11::shaders
