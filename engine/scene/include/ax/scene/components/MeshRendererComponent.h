#pragma once

#include "ax/core/Types.h"

namespace ax::scene {

// 网格渲染组件。
// meshUuid / materialUuid 指向 ax_assets 的资源；若为 0 则用引擎默认网格/材质。
struct MeshRendererComponent {
    ax::AssetId meshUuid     = 0;
    ax::AssetId materialUuid = 0;
};

} // namespace ax::scene
