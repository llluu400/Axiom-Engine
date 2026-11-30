#pragma once

#include <cstddef>

namespace ax::render {

// 预编译着色器字节码视图（DXBC）。仅借用外部存储，不持有所有权。
struct ShaderBlobView {
    const void* data = nullptr;
    std::size_t size = 0;
    [[nodiscard]] bool Empty() const { return data == nullptr || size == 0; }
};

} // namespace ax::render
