#pragma once

#include "ax/core/Result.h"

// 运行时编译仅在构建期开启 AX_ENABLE_RUNTIME_SHADER_COMPILE 时才引入 d3dcompiler。
#if defined(AX_ENABLE_RUNTIME_SHADER_COMPILE) && AX_ENABLE_RUNTIME_SHADER_COMPILE
#include <d3dcompiler.h>
#endif

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace ax::render_d3d11 {

// 运行时编译得到的字节码 blob（预编译路径下由 ShaderDesc::bytecode 直接提供）。
// 首次编译后落盘到 cacheDir，后续从磁盘加载（避免每帧编译）。
struct ShaderBytecode {
    std::vector<std::uint8_t> data;

    [[nodiscard]] const void* GetPointer() const { return data.data(); }
    [[nodiscard]] std::size_t GetSize() const { return data.size(); }
};

// 编译 HLSL 源码为 DXBC 字节码。
// 构建期关闭运行时编译时仍可调用，但总是返回错误。
Result<ShaderBytecode> CompileShader(
    std::string_view hlslSource,
    std::string_view entryPoint,
    std::string_view targetProfile,   // "vs_5_0" / "ps_5_0"
    bool             debugBuild,
    std::string_view cacheDir);       // 缓存目录（空 = 不缓存）

} // namespace ax::render_d3d11
