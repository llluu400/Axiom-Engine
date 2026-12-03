#pragma once

#include <cstddef>

namespace stringra::render {

// 预编译着色器字节码视图（D3D11 下为 DXBC）。不持有内存：
// 调用方需保证指向的数据在整个使用期间有效（内嵌数据为静态数组）。
struct ShaderBlobView {
    const void* data = nullptr;
    std::size_t size = 0;

    [[nodiscard]] bool Empty() const { return data == nullptr || size == 0; }
};

} // namespace stringra::render
