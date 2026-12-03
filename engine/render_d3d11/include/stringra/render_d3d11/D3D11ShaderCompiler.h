#pragma once

#include "stringra/core/Result.h"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#if defined(STRINGRA_ENABLE_RUNTIME_SHADER_COMPILE) && STRINGRA_ENABLE_RUNTIME_SHADER_COMPILE
#include <d3dcompiler.h>
#endif

namespace stringra::render_d3d11 {

// 用 D3DCompile 编译 HLSL 源码，返回字节码 blob。
// 首次编译后落盘到 cacheDir，后续从磁盘加载（避免每帧编译）。
// 仅在 STRINGRA_ENABLE_RUNTIME_SHADER_COMPILE=ON 的构建中可用。
struct ShaderBytecode {
    std::vector<std::uint8_t> data;

    [[nodiscard]] const void* GetPointer() const { return data.data(); }
    [[nodiscard]] std::size_t GetSize() const { return data.size(); }
};

Result<ShaderBytecode> CompileShader(
    std::string_view hlslSource,
    std::string_view entryPoint,
    std::string_view targetProfile,   // "vs_5_0" / "ps_5_0"
    bool             debugBuild,
    std::string_view cacheDir);       // 缓存目录（空 = 不缓存）

} // namespace stringra::render_d3d11
