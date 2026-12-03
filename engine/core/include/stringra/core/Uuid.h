#pragma once

#include "stringra/core/Result.h"
#include "stringra/core/Types.h"

#include <string>
#include <string_view>

namespace stringra {

// 生成非零的 64 位 ID。不同进程实例之间也尽量不碰撞（随机 + 时钟混合）。
[[nodiscard]] EntityId GenerateEntityId();

// 输出形如 "0x00000000000000A1" 的 16 进制字符串，序列化用。
[[nodiscard]] std::string ToHexId(std::uint64_t id);

// 解析带或不带 "0x" 前缀的 1–16 位十六进制字符串。
[[nodiscard]] Result<std::uint64_t> ParseHexId(std::string_view text);

} // namespace stringra
