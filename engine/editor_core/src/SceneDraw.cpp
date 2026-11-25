#include "ax/editor_core/SceneDraw.h"

#include "ax/editor_core/GpuResourceCache.h"
#include "ax/editor_core/Picking.h"
#include "ax/scene/World.h"
#include "ax/scene/components/LightComponents.h"
#include "ax/scene/components/MeshRendererComponent.h"
#include "ax/scene/components/TransformComponent.h"

#include <glm/glm.hpp>

#include <vector>

namespace ax::editor {

void SubmitSceneDraws(ax::scene::World& world,
                      ax::render::SceneRenderer& renderer,
                      GpuResourceCache& cache) {
    // ---- 灯光 ----
    ax::render::DirectionalLight dirLight;
    bool hasDirLight = false;
    std::vector<ax::render::PointLight> pointLights;

    const auto lightView =
        world.Registry().view<ax::scene::DirectionalLightComponent,
                              ax::scene::TransformComponent>();
    for (auto handle : lightView) {
        const auto* dl =
            world.Registry().try_get<ax::scene::DirectionalLightComponent>(handle);
        if (dl == nullptr) continue;
        const float len = glm::length(dl->direction);
        dirLight.direction =
            len > 1e-6f ? dl->direction / len : glm::vec3(0.0f, -1.0f, 0.0f);
        dirLight.color     = dl->color;
        dirLight.intensity = dl->intensity;
        hasDirLight = true;
        break;
    }
    if (!hasDirLight) {
        dirLight.direction = glm::normalize(glm::vec3(-0.5f, -1.0f, 0.3f));
        dirLight.intensity = 1.0f;
    }
    renderer.SetDirectionalLight(dirLight);

    const auto pointView =
        world.Registry().view<ax::scene::PointLightComponent,
                              ax::scene::TransformComponent>();
    for (auto handle : pointView) {
        const auto* pl = world.Registry().try_get<ax::scene::PointLightComponent>(handle);
        if (pl == nullptr) continue;

        ax::scene::Entity entity;
        entity.handle = handle;
        entity.world  = &world;
        if (const auto* u = world.Registry().try_get<ax::scene::UuidComponent>(handle)) {
            entity.uuid = u->uuid;
        }

        ax::render::PointLight light;
        light.position  = glm::vec3(ComputeEntityWorldMatrix(world, entity)[3]);
        light.color     = pl->color;
        light.intensity = pl->intensity;
        light.range     = pl->range;
        pointLights.push_back(light);
        if (pointLights.size() >= ax::render::kMaxPointLights) break;
    }
    renderer.SetPointLights(std::move(pointLights));

    // ---- 网格实体 ----
    const auto meshView =
        world.Registry().view<ax::scene::MeshRendererComponent,
                              ax::scene::TransformComponent>();
    for (auto handle : meshView) {
        const auto* mr = world.Registry().try_get<ax::scene::MeshRendererComponent>(handle);
        if (mr == nullptr) continue;

        ax::scene::Entity entity;
        entity.handle = handle;
        entity.world  = &world;
        if (const auto* u = world.Registry().try_get<ax::scene::UuidComponent>(handle)) {
            entity.uuid = u->uuid;
        }

        auto* mesh = cache.GetOrLoadMesh(mr->meshUuid, entity.GetName());
        if (mesh == nullptr || mesh->vertexBuffer == ax::render::kInvalidBuffer) continue;

        ax::render::DrawCall drawCall;
        drawCall.mesh     = mesh;
        drawCall.material = cache.GetOrLoadMaterial(mr->materialUuid, entity.GetName());
        drawCall.worldMatrix = ComputeEntityWorldMatrix(world, entity);
        drawCall.normalMatrix = glm::mat4(glm::mat3(
            glm::transpose(glm::inverse(glm::mat3(drawCall.worldMatrix)))));
        renderer.Submit(drawCall);
    }
}

} // namespace ax::editor
