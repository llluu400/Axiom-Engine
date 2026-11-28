#pragma once

#include "ax/core/Result.h"

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace ax::render_d3d11 {

// 已编译着色器字节码（DXBC）。
struct ShaderBytecode {
    std::vector<std::uint8_t> data;

    [[nodiscard]] const void* GetPointer() const { return data.data(); }
    [[nodiscard]] std::size_t GetSize() const { return data.size(); }
};

// 运行时编译是否可用（由 AX_ENABLE_RUNTIME_SHADER_COMPILE 决定）。
// 关闭时 CompileShader 返回 Unsupported，调用方必须提供预编译字节码。
[[nodiscard]] bool RuntimeCompilationEnabled();

// 用 D3DCompile 编译 HLSL 源码，返回字节码 blob。
// 首次编译后落盘到 cacheDir，后续从磁盘加载。
Result<ShaderBytecode> CompileShader(
    std::string_view hlslSource,
    std::string_view entryPoint,
    std::string_view targetProfile,   // "vs_5_0" / "ps_5_0"
    bool             debugBuild,
    std::string_view cacheDir);       // 缓存目录（空 = 不缓存）

} // namespace ax::render_d3d11
