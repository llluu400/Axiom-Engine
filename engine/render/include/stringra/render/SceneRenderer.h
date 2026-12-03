#pragma once

#include "stringra/render/Camera.h"
#include "stringra/render/IRenderDevice.h"
#include "stringra/render/Material.h"
#include "stringra/render/Mesh.h"
#include "stringra/render/RenderTypes.h"

#include <cstddef>
#include <vector>

namespace stringra::render {

// 把 draw call 的变换与材质打包进 CB_PerObject。
// material 为空时使用默认材质；独立成函数便于单元测试验证接线。
[[nodiscard]] CBPerObject BuildPerObjectConstants(const DrawCall& drawCall);

// SceneRenderer：收集 draw call + 灯光，提交到 IRenderDevice。
// 不是通用的场景图——M2 只做"把一帧要画的东西提交出去"。
class SceneRenderer {
public:
    // 上一帧 Render 的统计（用于 Stats 面板与性能基线 AC-25）。
    struct Stats {
        std::size_t drawCalls = 0;    // 实际提交的 draw call 数
        std::size_t triangles = 0;    // 实际提交的索引数 / 3
        std::size_t submitted = 0;    // Submit 的 draw call 数（含被跳过的）
    };

    void Clear();

    void SetCamera(const Camera& camera, float aspectWidthOverHeight);
    void SetDirectionalLight(const DirectionalLight& light);
    void SetPointLights(std::vector<PointLight> lights);

    // 纹理采样器（slot 0）。为空时不绑定，材质有 albedoTexture 时由编辑器提供。
    void SetSampler(SamplerHandle sampler) { sampler_ = sampler; }

    void Submit(DrawCall drawCall);

    // 把所有 draw call + 灯光 + 相机提交给 device。
    // 内部会按 pipeline 排序（减少状态切换）。
    void Render(IRenderDevice& device, PipelineHandle pipeline);

    [[nodiscard]] const Stats& GetStats() const { return stats_; }

private:
    Camera camera_{};
    float  aspect_ = 16.0f / 9.0f;
    DirectionalLight directionalLight_{};
    SamplerHandle    sampler_ = kInvalidSampler;
    std::vector<PointLight> pointLights_;
    std::vector<DrawCall> drawCalls_;
    Stats stats_{};
};

} // namespace stringra::render
