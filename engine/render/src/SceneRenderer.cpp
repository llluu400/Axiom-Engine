#include "stringra/render/SceneRenderer.h"

#include <algorithm>
#include <cstring>

namespace stringra::render {

CBPerObject BuildPerObjectConstants(const DrawCall& drawCall) {
    CBPerObject cb{};
    cb.model        = drawCall.worldMatrix;
    cb.normalMatrix = drawCall.normalMatrix;

    const Material defaultMaterial{};
    const Material& material = drawCall.material != nullptr ? *drawCall.material : defaultMaterial;
    cb.albedo         = glm::vec4(material.albedo, material.metallic);
    const float hasAlbedoTexture =
        material.albedoTexture != kInvalidTexture ? 1.0f : 0.0f;
    cb.materialParams = glm::vec4(material.smoothness, hasAlbedoTexture, 0.0f, 0.0f);
    return cb;
}

void SceneRenderer::Clear() {
    drawCalls_.clear();
    directionalLight_ = DirectionalLight{};
    pointLights_.clear();
    pointLights_.reserve(kMaxPointLights);
    stats_ = Stats{};
}

void SceneRenderer::SetCamera(const Camera& camera, float aspectWidthOverHeight) {
    camera_ = camera;
    aspect_ = aspectWidthOverHeight;
}

void SceneRenderer::SetDirectionalLight(const DirectionalLight& light) {
    directionalLight_ = light;
}

void SceneRenderer::SetPointLights(std::vector<PointLight> lights) {
    if (lights.size() > kMaxPointLights) {
        lights.resize(kMaxPointLights);
    }
    pointLights_ = std::move(lights);
}

void SceneRenderer::Submit(DrawCall drawCall) {
    drawCalls_.push_back(drawCall);
}

void SceneRenderer::Render(IRenderDevice& device, PipelineHandle pipeline) {
    stats_ = Stats{};
    stats_.submitted = drawCalls_.size();

    // -----------------------------------------------------------
    // 1. 相机 & 光照常量缓冲
    // -----------------------------------------------------------
    CBPerFrame cbFrame{};
    cbFrame.viewProj      = camera_.ViewProjectionMatrix(aspect_);
    cbFrame.cameraPos     = glm::vec4(camera_.position, 1.0f);
    cbFrame.lightDirCount = glm::vec4(
        glm::normalize(directionalLight_.direction),
        static_cast<float>(pointLights_.size()));
    cbFrame.lightColor    = glm::vec4(
        directionalLight_.color * directionalLight_.intensity,
        1.0f);

    CBPerLight cbLight{};
    for (std::size_t i = 0; i < pointLights_.size(); ++i) {
        const auto& pl = pointLights_[i];
        cbLight.pointLights[i].positionRange    = glm::vec4(pl.position, pl.range);
        cbLight.pointLights[i].colorIntensity   = glm::vec4(pl.color * pl.intensity, 1.0f);
    }

    // 注意：glm 列主序，HLSL 默认也列主序——直接上传即可，不需要转置。
    // -----------------------------------------------------------

    // 创建一次性的 constant buffer（MVP 简化做法：每帧 new 一个，M3 才做 pooling）
    auto frameCbResult = device.CreateBuffer(
        BufferDesc{sizeof(CBPerFrame), BufferUsage::Constant, MemoryUsage::Upload, "CB_PerFrame"},
        &cbFrame);
    auto lightCbResult = device.CreateBuffer(
        BufferDesc{sizeof(CBPerLight), BufferUsage::Constant, MemoryUsage::Upload, "CB_PerLight"},
        &cbLight);

    if (!frameCbResult || !lightCbResult) {
        // MVP：不能创建 CB 就跳过渲染；不抛异常
        return;
    }

    // -----------------------------------------------------------
    // 2. 按 pipeline 排序（目前所有 draw call 用同一个 pipeline，排序无效果，
    //    但为 M3 接入多材质多 pipeline 预留）
    // -----------------------------------------------------------
    auto keyForDraw = [](const DrawCall& dc) -> std::uint64_t {
        // MVP 用 pipelineHandle 做 key；多材质时用材质哈希
        return reinterpret_cast<std::uintptr_t>(dc.material);  // 简化：按材质指针排序
    };

    std::sort(drawCalls_.begin(), drawCalls_.end(),
              [&](const DrawCall& a, const DrawCall& b) {
                  return keyForDraw(a) < keyForDraw(b);
              });

    // -----------------------------------------------------------
    // 3. 设置 pipeline + 全局 CB
    // -----------------------------------------------------------
    device.SetPipeline(pipeline);
    device.SetConstantBuffer(0, frameCbResult.value());
    device.SetConstantBuffer(1, lightCbResult.value());
    if (sampler_ != kInvalidSampler) {
        device.SetSampler(0, sampler_);
    }

    // 默认视口（后续允许外部 SetViewport）
    // device.SetViewport 由调用方（sandbox）在 BeginFrame 后立即调用

    // -----------------------------------------------------------
    // 4. 逐个 draw call
    // -----------------------------------------------------------
    for (const DrawCall& dc : drawCalls_) {
        if (!dc.mesh || dc.mesh->indices.empty()) {
            continue;
        }
        if (dc.mesh->vertexBuffer == kInvalidBuffer ||
            dc.mesh->indexBuffer  == kInvalidBuffer) {
            continue;
        }

        const CBPerObject cbObject = BuildPerObjectConstants(dc);

        auto objCbResult = device.CreateBuffer(
            BufferDesc{sizeof(CBPerObject), BufferUsage::Constant, MemoryUsage::Upload, "CB_PerObject"},
            &cbObject);

        if (!objCbResult) {
            continue;
        }

        device.SetConstantBuffer(2, objCbResult.value());
        // 无纹理时显式解绑，避免上一 draw call 的贴图串色。
        const TextureHandle albedoTexture =
            dc.material != nullptr ? dc.material->albedoTexture : kInvalidTexture;
        device.SetShaderResource(0, albedoTexture);
        device.SetVertexBuffer(dc.mesh->vertexBuffer);
        device.SetIndexBuffer(dc.mesh->indexBuffer, 0, IndexFormat::UInt32);
        device.DrawIndexed(
            static_cast<std::uint32_t>(dc.mesh->indices.size()),
            0, 0);

        ++stats_.drawCalls;
        stats_.triangles += dc.mesh->indices.size() / 3;

        device.DestroyBuffer(objCbResult.value());
    }

    // -----------------------------------------------------------
    // 5. 释放帧资源（下一帧会重新创建）
    // -----------------------------------------------------------
    device.DestroyBuffer(frameCbResult.value());
    device.DestroyBuffer(lightCbResult.value());
}

} // namespace stringra::render
