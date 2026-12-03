#pragma once

#include "stringra/math/Aabb.h"

#include <cmath>
#include <cstddef>
#include <utility>

namespace stringra {

struct Ray {
    glm::vec3 origin{0.0f};
    glm::vec3 direction{0.0f, 0.0f, -1.0f};  // 期望为单位向量
};

// 射线-AABB（slab 法）。命中返回 true，outDistance 为进入距离（可为 nullptr）。
[[nodiscard]] inline bool IntersectRayAabb(const Ray& ray,
                                           const Aabb& aabb,
                                           float maxDistance,
                                           float* outDistance = nullptr) {
    float tMin = 0.0f;
    float tMax = maxDistance;
    constexpr float kEpsilon = 1e-8f;

    for (int axis = 0; axis < 3; ++axis) {
        const float origin = ray.origin[axis];
        const float direction = ray.direction[axis];

        if (std::abs(direction) < kEpsilon) {
            if (origin < aabb.minCorner[axis] || origin > aabb.maxCorner[axis]) {
                return false;
            }
            continue;
        }

        const float invDirection = 1.0f / direction;
        float t1 = (aabb.minCorner[axis] - origin) * invDirection;
        float t2 = (aabb.maxCorner[axis] - origin) * invDirection;
        if (t1 > t2) {
            std::swap(t1, t2);
        }

        tMin = std::max(tMin, t1);
        tMax = std::min(tMax, t2);
        if (tMin > tMax) {
            return false;
        }
    }

    if (outDistance != nullptr) {
        *outDistance = tMin;
    }
    return true;
}

// 射线-OBB：把射线变换到 OBB 局部空间后按 AABB 求交。
[[nodiscard]] inline bool IntersectRayObb(const Ray& ray,
                                          const Obb& obb,
                                          float maxDistance,
                                          float* outDistance = nullptr) {
    const glm::mat4 world = obb.ToWorldMatrix();
    const glm::mat4 inverseWorld = glm::inverse(world);

    const glm::vec3 localOrigin =
        glm::vec3(inverseWorld * glm::vec4(ray.origin, 1.0f));
    const glm::vec3 localDirection =
        glm::vec3(inverseWorld * glm::vec4(ray.direction, 0.0f));

    const float directionLength = glm::length(localDirection);
    if (directionLength < 1e-8f) {
        return false;
    }

    Ray localRay;
    localRay.origin = localOrigin;
    localRay.direction = localDirection / directionLength;

    // 变换后方向被缩放，距离换算回世界空间。
    const Aabb localAabb{
        glm::vec3(-obb.halfExtents.x, -obb.halfExtents.y, -obb.halfExtents.z),
        glm::vec3(obb.halfExtents.x, obb.halfExtents.y, obb.halfExtents.z)};

    float localDistance = 0.0f;
    if (!IntersectRayAabb(localRay, localAabb,
                          maxDistance * directionLength, &localDistance)) {
        return false;
    }

    if (outDistance != nullptr) {
        *outDistance = localDistance / directionLength;
    }
    return true;
}

// 变换射线到世界空间（world 不应含非均匀缩放，否则方向长度不为 1 时自动归一化）。
[[nodiscard]] inline Ray TransformRay(const glm::mat4& world, const Ray& ray) {
    Ray result;
    result.origin = glm::vec3(world * glm::vec4(ray.origin, 1.0f));

    const glm::vec3 direction = glm::vec3(world * glm::vec4(ray.direction, 0.0f));
    const float length = glm::length(direction);
    result.direction = length > 1e-8f ? direction / length : ray.direction;
    return result;
}

} // namespace stringra
