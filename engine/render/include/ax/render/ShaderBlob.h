#pragma once

#include <cstddef>
#include <cstdint>

namespace ax::render {

// 预编译着色器字节码（D3D11 下为 DXBC）。
// 仅描述“一段只读字节”，不持有所有权；生命周期由提供方（内嵌数组/资源）保证。
struct ShaderBlobView {
    const std::uint8_t* data = nullptr;
    std::size_t         size = 0;

    [[nodiscard]] bool Valid() const { return data != nullptr && size > 0; }
};

} // namespace ax::render
