#define GLM_ENABLE_EXPERIMENTAL
#include "stringra/editor_core/Picking.h"

#include "stringra/scene/components/Hierarchy.h"
#include "stringra/scene/components/MeshRendererComponent.h"
#include "stringra/scene/components/TransformComponent.h"

#include <glm/gtx/matrix_decompose.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace stringra::editor {

namespace {

// Möller–Trumbore。t 沿射线方向（未归一化的局部方向也能得到正确的世界距离，
// 因为局部方向就是世界单位方向经模型矩阵变换的结果）。
bool RayTriangle(const glm::vec3& origin, const glm::vec3& dir,
                 const glm::vec3& a, const glm::vec3& b, const glm::vec3& c,
                 float& t) {
    const glm::vec3 e1 = b - a;
    const glm::vec3 e2 = c - a;
    const glm::vec3 p  = glm::cross(dir, e2);
    const float det = glm::dot(e1, p);
    if (std::abs(det) < 1e-8f) return false;

    const float invDet = 1.0f / det;
    const glm::vec3 tvec = origin - a;
    const float u = glm::dot(tvec, p) * invDet;
    if (u < 0.0f || u > 1.0f) return false;

    const glm::vec3 q = glm::cross(tvec, e1);
    const float v = glm::dot(dir, q) * invDet;
    if (v < 0.0f || u + v > 1.0f) return false;

    t = glm::dot(e2, q) * invDet;
    return t > 0.0f;
}

// 世界点 → 屏幕像素坐标。点在相机后方（clip.w <= 0）时返回 false。
bool ProjectToScreen(const glm::mat4& viewProj, const glm::vec3& point,
                     float screenWidth, float screenHeight, glm::vec2& screen) {
    const glm::vec4 clip = viewProj * glm::vec4(point, 1.0f);
    if (clip.w <= 1e-6f) return false;
    const glm::vec3 ndc = glm::vec3(clip) / clip.w;
    screen.x = (ndc.x * 0.5f + 0.5f) * screenWidth;
    screen.y = (0.5f - ndc.y * 0.5f) * screenHeight;
    return true;
}

} // namespace

glm::mat4 ComputeEntityWorldMatrix(stringra::scene::World& world,
                                   const stringra::scene::Entity& entity) {
    glm::mat4 local{1.0f};
    if (const auto* t = entity.Get<stringra::scene::TransformComponent>()) {
        local = t->LocalMatrix();
    }
    const auto parent = world.GetParent(entity);
    if (parent.IsValid() && parent.handle != entity.handle) {
        return ComputeEntityWorldMatrix(world, parent) * local;
    }
    return local;
}

PickRay MakePickRay(const stringra::render::Camera& camera,
                    float aspectWidthOverHeight,
                    float screenX, float screenY,
                    float screenWidth, float screenHeight) {
    PickRay ray;
    ray.origin = camera.position;

    const float w = std::max(screenWidth, 1.0f);
    const float h = std::max(screenHeight, 1.0f);
    const glm::vec3 ndc(
        (screenX / w) * 2.0f - 1.0f,
        1.0f - (screenY / h) * 2.0f,
        0.5f);

    const glm::mat4 inverseViewProj =
        glm::inverse(camera.ViewProjectionMatrix(aspectWidthOverHeight));
    const glm::vec4 world = inverseViewProj * glm::vec4(ndc, 1.0f);
    if (std::abs(world.w) < 1e-8f) return ray;

    const glm::vec3 point = glm::vec3(world) / world.w;
    const glm::vec3 delta = point - ray.origin;
    const float length = glm::length(delta);
    if (length > 1e-6f) ray.direction = delta / length;
    return ray;
}

std::optional<PickHit> PickEntity(stringra::scene::World& world, const PickRay& ray,
                                  const PickMeshLookup& lookup, float maxDistance) {
    if (lookup == nullptr) return std::nullopt;

    std::optional<PickHit> best;
    const auto view = world.Registry().view<stringra::scene::MeshRendererComponent>();
    for (auto handle : view) {
        const auto* mr = world.Registry().try_get<stringra::scene::MeshRendererComponent>(handle);
        if (mr == nullptr) continue;

        stringra::scene::Entity entity;
        entity.handle = handle;
        entity.world  = &world;
        if (const auto* uuid = world.Registry().try_get<stringra::scene::UuidComponent>(handle)) {
            entity.uuid = uuid->uuid;
        } else {
            continue;
        }

        const stringra::render::Mesh* mesh = lookup(mr->meshUuid);
        if (mesh == nullptr || mesh->vertices.empty() || mesh->indices.size() < 3) continue;

        const glm::mat4 model = ComputeEntityWorldMatrix(world, entity);
        const float det = glm::determinant(glm::mat3(model));
        if (std::abs(det) < 1e-8f) continue;

        const glm::mat4 inverseModel = glm::inverse(model);
        const glm::vec3 localOrigin =
            glm::vec3(inverseModel * glm::vec4(ray.origin, 1.0f));
        const glm::vec3 localDir =
            glm::mat3(inverseModel) * ray.direction;

        float nearest = maxDistance;
        for (std::size_t i = 0; i + 2 < mesh->indices.size(); i += 3) {
            const auto& v0 = mesh->vertices[mesh->indices[i]];
            const auto& v1 = mesh->vertices[mesh->indices[i + 1]];
            const auto& v2 = mesh->vertices[mesh->indices[i + 2]];
            float t = 0.0f;
            if (RayTriangle(localOrigin, localDir,
                            v0.position, v1.position, v2.position, t) &&
                t < nearest) {
                nearest = t;
                best = PickHit{entity.uuid, t};
            }
        }
    }
    return best;
}

std::vector<stringra::EntityId> PickEntitiesInScreenRect(
    stringra::scene::World& world, const stringra::render::Camera& camera,
    float aspectWidthOverHeight,
    float minX, float minY, float maxX, float maxY,
    float screenWidth, float screenHeight,
    const PickMeshLookup& lookup) {
    std::vector<stringra::EntityId> result;
    if (lookup == nullptr) return result;

    if (minX > maxX) std::swap(minX, maxX);
    if (minY > maxY) std::swap(minY, maxY);

    const glm::mat4 viewProj =
        camera.ViewProjectionMatrix(aspectWidthOverHeight);
    const auto view = world.Registry().view<stringra::scene::MeshRendererComponent>();
    for (auto handle : view) {
        const auto* mr = world.Registry().try_get<stringra::scene::MeshRendererComponent>(handle);
        if (mr == nullptr) continue;

        stringra::scene::Entity entity;
        entity.handle = handle;
        entity.world  = &world;
        const auto* uuid = world.Registry().try_get<stringra::scene::UuidComponent>(handle);
        if (uuid == nullptr) continue;
        entity.uuid = uuid->uuid;

        const stringra::render::Mesh* mesh = lookup(mr->meshUuid);
        if (mesh == nullptr || mesh->vertices.empty()) continue;

        // 局部包围盒
        glm::vec3 localMin(std::numeric_limits<float>::max());
        glm::vec3 localMax(std::numeric_limits<float>::lowest());
        for (const auto& v : mesh->vertices) {
            localMin = glm::min(localMin, v.position);
            localMax = glm::max(localMax, v.position);
        }

        const glm::mat4 model = ComputeEntityWorldMatrix(world, entity);
        for (int corner = 0; corner < 8; ++corner) {
            const glm::vec3 local(
                (corner & 1) ? localMax.x : localMin.x,
                (corner & 2) ? localMax.y : localMin.y,
                (corner & 4) ? localMax.z : localMin.z);
            const glm::vec3 worldPos = glm::vec3(model * glm::vec4(local, 1.0f));

            glm::vec2 screen;
            if (!ProjectToScreen(viewProj, worldPos, screenWidth, screenHeight, screen)) {
                continue;
            }
            if (screen.x >= minX && screen.x <= maxX &&
                screen.y >= minY && screen.y <= maxY) {
                result.push_back(entity.uuid);
                break;
            }
        }
    }
    return result;
}

// ===========================================================================
// M5-2：换父保持世界变换
// ===========================================================================

glm::mat4 ComputeLocalMatrixUnderParent(const glm::mat4& childWorld,
                                        const glm::mat4& newParentWorld) {
    return glm::inverse(newParentWorld) * childWorld;
}

bool DecomposeTRS(const glm::mat4& local,
                  glm::vec3& outPosition,
                  glm::quat& outRotation,
                  glm::vec3& outScale) {
    glm::vec3 skew(0.0f);
    glm::vec4 perspective(0.0f);
    if (!glm::decompose(local, outScale, outRotation, outPosition, skew, perspective)) {
        return false;   // 奇异矩阵（零缩放等）不可逆，拒绝写回
    }
    return std::isfinite(outScale.x) && std::isfinite(outScale.y) &&
           std::isfinite(outScale.z);
}

} // namespace stringra::editor
