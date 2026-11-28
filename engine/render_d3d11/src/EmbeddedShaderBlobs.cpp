#include "ax/render_d3d11/EmbeddedShaders.h"

// 生成文件位于构建目录（engine/render_d3d11/CMakeLists.txt 负责加入 include 路径）。
namespace ax::render_d3d11::shaders {

namespace {

#include "EmbeddedShaderBytecode.inl"

#if defined(AX_ENABLE_RUNTIME_SHADER_COMPILE) && AX_ENABLE_RUNTIME_SHADER_COMPILE
#include "EmbeddedShaderSources.inl"
#endif

} // namespace

ax::render::ShaderBlobView BlinnPhongVS() { return {kBlinnPhongVS, sizeof(kBlinnPhongVS)}; }
ax::render::ShaderBlobView BlinnPhongPS() { return {kBlinnPhongPS, sizeof(kBlinnPhongPS)}; }
ax::render::ShaderBlobView OutlineVS()   { return {kOutlineVS, sizeof(kOutlineVS)}; }
ax::render::ShaderBlobView OutlinePS()   { return {kOutlinePS, sizeof(kOutlinePS)}; }

const char* BlinnPhongVSSource() {
#if defined(AX_ENABLE_RUNTIME_SHADER_COMPILE) && AX_ENABLE_RUNTIME_SHADER_COMPILE
    return kBlinnPhongVSSource;
#else
    return "";
#endif
}

const char* BlinnPhongPSSource() {
#if defined(AX_ENABLE_RUNTIME_SHADER_COMPILE) && AX_ENABLE_RUNTIME_SHADER_COMPILE
    return kBlinnPhongPSSource;
#else
    return "";
#endif
}

const char* OutlineVSSource() {
#if defined(AX_ENABLE_RUNTIME_SHADER_COMPILE) && AX_ENABLE_RUNTIME_SHADER_COMPILE
    return kOutlineVSSource;
#else
    return "";
#endif
}

const char* OutlinePSSource() {
#if defined(AX_ENABLE_RUNTIME_SHADER_COMPILE) && AX_ENABLE_RUNTIME_SHADER_COMPILE
    return kOutlinePSSource;
#else
    return "";
#endif
}

} // namespace ax::render_d3d11::shaders
