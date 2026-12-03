#pragma once

#include "stringra/core/Types.h"

#include <cstring>

namespace stringra::assets {

// 资源类型标签（8 字节，编译期固定）。
enum class AssetType : std::uint8_t {
    Unknown   = 0,
    Mesh      = 'M',  // 1 字节类型 + 7 字节 padding = 8 字节
    Material  = 'A',
    Texture   = 'T',
    AudioClip = 'S',
};

// AssetId：64 位 UUID + 类型标签。
// 和 stringra::AssetId (uint64_t) 不同——这个是带类型信息的复合 ID。
struct AssetHandle {
    stringra::EntityId  uuid       = stringra::kInvalidEntityId;
    AssetType     type       = AssetType::Unknown;

    bool IsValid() const { return uuid != stringra::kInvalidEntityId; }

    bool operator==(const AssetHandle& o) const {
        return uuid == o.uuid && type == o.type;
    }
    bool operator!=(const AssetHandle& o) const { return !(*this == o); }
};

} // namespace stringra::assets
