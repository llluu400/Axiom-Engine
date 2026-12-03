#pragma once

#include "stringra/math/Aabb.h"

#include <array>

namespace stringra {

// 6 个平面（法线已归一化，朝向视锥内部为正方向）。
struct Frustum {
    std::array<glm::vec4, 6> planes{};

    // 从 view * projection 提取平面（D3D 深度 0..1 约定）。
    [[nodiscard]] static Frustum FromViewProjection(const glm::mat4& viewProjection) {
        auto row = [&viewProjection](int index) {
            return glm::vec4(viewProjection[0][index], viewProjection[1][index],
                             viewProjection[2][index], viewProjection[3][index]);
        };

        const glm::vec4 row0 = row(0);
        const glm::vec4 row1 = row(1);
        const glm::vec4 row2 = row(2);
        const glm::vec4 row3 = row(3);

        Frustum frustum;
        frustum.planes[0] = row3 + row0;  // left
        frustum.planes[1] = row3 - row0;  // right
        frustum.planes[2] = row3 + row1;  // bottom
        frustum.planes[3] = row3 - row1;  // top
        frustum.planes[4] = row2;         // near (z >= 0)
        frustum.planes[5] = row3 - row2;  // far

        for (glm::vec4& plane : frustum.planes) {
            const float length = glm::length(glm::vec3(plane));
            if (length > 1e-8f) {
                plane /= length;
            }
        }
        return frustum;
    }

    // 保守剔除：AABB 的"最远角点"在所有平面内侧才算可见。
    [[nodiscard]] bool TestAabb(const Aabb& aabb) const {
        for (const glm::vec4& plane : planes) {
            const glm::vec3 normal(plane);
            const glm::vec3 positiveVertex = glm::vec3(
                normal.x >= 0.0f ? aabb.maxCorner.x : aabb.minCorner.x,
                normal.y >= 0.0f ? aabb.maxCorner.y : aabb.minCorner.y,
                normal.z >= 0.0f ? aabb.maxCorner.z : aabb.minCorner.z);

            if (glm::dot(normal, positiveVertex) + plane.w < 0.0f) {
                return false;
            }
        }
        return true;
    }
};

} // namespace stringra
