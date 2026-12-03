#pragma once

#include "stringra/math/Math.h"

namespace stringra::scene {

// 局部变换。
// 层级世界变换由 World::ComputeWorldMatrix(entity) 拼接父链。
struct TransformComponent {
    glm::vec3 position{0.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
    glm::vec3 scale{1.0f};

    [[nodiscard]] glm::mat4 LocalMatrix() const {
        // T * R * S（右手系 +Y up +Z 朝相机）
        glm::mat4 m(1.0f);
        m = glm::translate(m, position);
        m = m * glm::mat4_cast(rotation);
        m = glm::scale(m, scale);
        return m;
    }

    // 法线矩阵：(M)^(-T) 的左上 3x3。
    // 非均匀缩放场景下必须用它，否则法线被畸变。
    [[nodiscard]] glm::mat3 NormalMatrix() const {
        const glm::mat4 m = LocalMatrix();
        const glm::mat3 upper = glm::mat3(m);
        return glm::transpose(glm::inverse(upper));
    }
};

} // namespace stringra::scene
