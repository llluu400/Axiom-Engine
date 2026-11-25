#pragma once

#include "ax/render/SceneRenderer.h"

namespace ax::scene {
class World;
}

namespace ax::editor {

struct GpuResourceCache;

// 把世界中的方向光/点光与所有网格实体提交到 renderer。
// 调用方负责 SetCamera / SetSampler / Render（编辑器还要追加选中描边）。
void SubmitSceneDraws(ax::scene::World& world,
                      ax::render::SceneRenderer& renderer,
                      GpuResourceCache& cache);

} // namespace ax::editor
