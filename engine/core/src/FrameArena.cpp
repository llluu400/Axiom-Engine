#include "stringra/core/FrameArena.h"

#include <cassert>
#include <cstdint>

namespace stringra {

FrameArena::FrameArena(std::size_t capacityBytes)
    : buffer_(capacityBytes > 0 ? std::make_unique<std::uint8_t[]>(capacityBytes) : nullptr),
      capacity_(capacityBytes) {}

FrameArena::~FrameArena() = default;

void FrameArena::Reset() {
    offset_ = 0;
}

void* FrameArena::Allocate(std::size_t size, std::size_t alignment) {
    if (size == 0 || buffer_ == nullptr) {
        return nullptr;
    }
    if (alignment == 0 || (alignment & (alignment - 1)) != 0) {
        assert(false && "FrameArena alignment must be a power of two");
        return nullptr;
    }

    const std::uintptr_t base = reinterpret_cast<std::uintptr_t>(buffer_.get());
    const std::uintptr_t current = base + offset_;
    const std::uintptr_t aligned =
        (current + static_cast<std::uintptr_t>(alignment) - 1u) &
        ~(static_cast<std::uintptr_t>(alignment) - 1u);

    if (aligned < current) {
        return nullptr;  // 地址回绕（理论上不可达，防御性判断）
    }

    const std::size_t newOffset =
        static_cast<std::size_t>(aligned - base) + size;
    if (newOffset > capacity_) {
        return nullptr;
    }

    offset_ = newOffset;
    return reinterpret_cast<void*>(aligned);
}

} // namespace stringra
