#pragma once

#include <cstddef>
#include <cstdint>

namespace stringra {

// 稳定 ID：0 表示无效。序列化时以 16 进制字符串表示。
using EntityId = std::uint64_t;
using AssetId = std::uint64_t;

inline constexpr EntityId kInvalidEntityId = 0;
inline constexpr AssetId kInvalidAssetId = 0;

} // namespace stringra

#define STRINGRA_NODISCARD [[nodiscard]]
#define STRINGRA_MAYBE_UNUSED [[maybe_unused]]
