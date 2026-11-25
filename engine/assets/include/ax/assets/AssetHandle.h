#pragma once

#include "ax/core/Types.h"

#include <cstring>

namespace ax::assets {

// 资源类型标签（8 字节，编译期固定）。
enum class AssetType : std::uint8_t {
    Unknown   = 0,
    Mesh      = 'M',  // 1 字节类型 + 7 字节 padding = 8 字节
    Material  = 'A',
    Texture   = 'T',
    AudioClip = 'S',
};

// AssetId：64 位 UUID + 类型标签。
// 和 ax::AssetId (uint64_t) 不同——这个是带类型信息的复合 ID。
struct AssetHandle {
    ax::EntityId  uuid       = ax::kInvalidEntityId;
    AssetType     type       = AssetType::Unknown;

    bool IsValid() const { return uuid != ax::kInvalidEntityId; }

    bool operator==(const AssetHandle& o) const {
        return uuid == o.uuid && type == o.type;
    }
    bool operator!=(const AssetHandle& o) const { return !(*this == o); }
};

} // namespace ax::assets
