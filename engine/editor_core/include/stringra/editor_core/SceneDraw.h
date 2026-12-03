#pragma once

#include "stringra/render/SceneRenderer.h"

namespace stringra::scene {
class World;
}

namespace stringra::editor {

struct GpuResourceCache;

// 把世界中的方向光/点光与所有网格实体提交到 renderer。
// 调用方负责 SetCamera / SetSampler / Render（编辑器还要追加选中描边）。
void SubmitSceneDraws(stringra::scene::World& world,
                      stringra::render::SceneRenderer& renderer,
                      GpuResourceCache& cache);

} // namespace stringra::editor
