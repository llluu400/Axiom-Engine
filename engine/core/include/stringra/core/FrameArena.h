#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>

namespace stringra {

// 每帧重置的线性分配器，用于临时数组（拾取结果、材质数组等）。
// 返回的指针只在当前帧内有效；耗尽时返回 nullptr，由调用方处理。
class FrameArena {
public:
    explicit FrameArena(std::size_t capacityBytes);
    ~FrameArena();

    FrameArena(const FrameArena&) = delete;
    FrameArena& operator=(const FrameArena&) = delete;
    FrameArena(FrameArena&&) = delete;
    FrameArena& operator=(FrameArena&&) = delete;

    void Reset();

    // alignment 必须是 2 的幂；返回 nullptr 表示容量不足。
    [[nodiscard]] void* Allocate(std::size_t size, std::size_t alignment = alignof(std::max_align_t));

    [[nodiscard]] std::size_t Capacity() const noexcept { return capacity_; }
    [[nodiscard]] std::size_t Used() const noexcept { return offset_; }

private:
    std::unique_ptr<std::uint8_t[]> buffer_;
    std::size_t capacity_ = 0;
    std::size_t offset_ = 0;
};

} // namespace stringra
