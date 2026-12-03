#pragma once

#include "stringra/math/Math.h"

#include <algorithm>
#include <array>

namespace stringra {

struct Aabb {
    glm::vec3 minCorner{0.0f};
    glm::vec3 maxCorner{0.0f};

    [[nodiscard]] static Aabb FromCenterExtents(const glm::vec3& center, const glm::vec3& extents) {
        return Aabb{center - extents, center + extents};
    }

    [[nodiscard]] glm::vec3 Center() const { return (minCorner + maxCorner) * 0.5f; }
    [[nodiscard]] glm::vec3 Extents() const { return (maxCorner - minCorner) * 0.5f; }
    [[nodiscard]] glm::vec3 Size() const { return maxCorner - minCorner; }

    [[nodiscard]] bool Contains(const glm::vec3& point) const {
        return point.x >= minCorner.x && point.x <= maxCorner.x &&
               point.y >= minCorner.y && point.y <= maxCorner.y &&
               point.z >= minCorner.z && point.z <= maxCorner.z;
    }

    // 用世界矩阵变换 8 个角点后重新包围（简单可靠，MVP 够用）。
    [[nodiscard]] Aabb Transformed(const glm::mat4& matrix) const {
        const std::array<glm::vec3, 8> corners = {
            glm::vec3(minCorner.x, minCorner.y, minCorner.z),
            glm::vec3(minCorner.x, minCorner.y, maxCorner.z),
            glm::vec3(minCorner.x, maxCorner.y, minCorner.z),
            glm::vec3(minCorner.x, maxCorner.y, maxCorner.z),
            glm::vec3(maxCorner.x, minCorner.y, minCorner.z),
            glm::vec3(maxCorner.x, minCorner.y, maxCorner.z),
            glm::vec3(maxCorner.x, maxCorner.y, minCorner.z),
            glm::vec3(maxCorner.x, maxCorner.y, maxCorner.z),
        };

        Aabb result;
        bool first = true;
        for (const glm::vec3& corner : corners) {
            const glm::vec3 point = glm::vec3(matrix * glm::vec4(corner, 1.0f));
            if (first) {
                result.minCorner = point;
                result.maxCorner = point;
                first = false;
            } else {
                result.minCorner = glm::min(result.minCorner, point);
                result.maxCorner = glm::max(result.maxCorner, point);
            }
        }
        return result;
    }
};

struct Obb {
    glm::vec3 center{0.0f};
    glm::vec3 halfExtents{0.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};

    [[nodiscard]] static Obb FromAabb(const Aabb& aabb) {
        return Obb{aabb.Center(), aabb.Extents(), glm::quat(1.0f, 0.0f, 0.0f, 0.0f)};
    }

    [[nodiscard]] glm::mat4 ToWorldMatrix() const {
        return glm::translate(glm::mat4(1.0f), center) * glm::mat4_cast(rotation);
    }
};

} // namespace stringra
