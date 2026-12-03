#pragma once

#include "stringra/core/Types.h"

namespace stringra::scene {

// 网格渲染组件。
// meshUuid / materialUuid 指向 stringra_assets 的资源；若为 0 则用引擎默认网格/材质。
struct MeshRendererComponent {
    stringra::AssetId meshUuid     = 0;
    stringra::AssetId materialUuid = 0;
};

} // namespace stringra::scene
