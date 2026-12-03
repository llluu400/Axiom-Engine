#pragma once

#include "stringra/math/Math.h"

#include <algorithm>
#include <cmath>

namespace stringra {

// 局部矩阵 = T * R * S；世界矩阵 = 父世界 * 局部。
// 序列化使用欧拉角（XYZ 顺序，单位度），运行时使用四元数。
struct Transform {
    glm::vec3 position{0.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
    glm::vec3 scale{1.0f};

    [[nodiscard]] glm::mat4 ToMatrix() const;
    [[nodiscard]] glm::mat4 NormalMatrix() const;
    void SetFromMatrix(const glm::mat4& matrix);
};

[[nodiscard]] inline glm::mat4 ComposeLocalMatrix(const Transform& transform) {
    glm::mat4 translation = glm::translate(glm::mat4(1.0f), transform.position);
    glm::mat4 rotation = glm::mat4_cast(transform.rotation);
    glm::mat4 scaling = glm::scale(glm::mat4(1.0f), transform.scale);
    return translation * rotation * scaling;
}

[[nodiscard]] inline glm::mat4 ComposeWorldMatrix(const glm::mat4& parentWorld,
                                                  const Transform& transform) {
    return parentWorld * ComposeLocalMatrix(transform);
}

// 欧拉角顺序 XYZ（度）→ 四元数：q = qz * qy * qx。
[[nodiscard]] inline glm::quat QuatFromEulerDegrees(const glm::vec3& degrees) {
    const glm::vec3 radians = glm::vec3(ToRadians(degrees.x), ToRadians(degrees.y),
                                        ToRadians(degrees.z));
    const glm::quat qx = glm::angleAxis(radians.x, glm::vec3(1.0f, 0.0f, 0.0f));
    const glm::quat qy = glm::angleAxis(radians.y, glm::vec3(0.0f, 1.0f, 0.0f));
    const glm::quat qz = glm::angleAxis(radians.z, glm::vec3(0.0f, 0.0f, 1.0f));
    return glm::normalize(qz * qy * qx);
}

// 四元数 → 欧拉角 XYZ（度）。在 y = ±90° 的万向节锁处分量为 0 的等价解。
[[nodiscard]] inline glm::vec3 EulerDegreesFromQuat(const glm::quat& rotation) {
    const glm::mat3 m = glm::mat3_cast(glm::normalize(rotation));

    const float sinY = std::clamp(-m[0][2], -1.0f, 1.0f);
    const float y = std::asin(sinY);
    const float cosY = std::cos(y);

    float x = 0.0f;
    float z = 0.0f;
    if (std::abs(cosY) > 1e-5f) {
        x = std::atan2(m[1][2], m[2][2]);
        z = std::atan2(m[0][1], m[0][0]);
    } else {
        z = 0.0f;
        x = std::atan2(-m[2][1], m[1][1]);
    }

    return glm::vec3(ToDegrees(x), ToDegrees(y), ToDegrees(z));
}

inline glm::mat4 Transform::ToMatrix() const {
    return ComposeLocalMatrix(*this);
}

inline glm::mat4 Transform::NormalMatrix() const {
    // 逆转置用于法线；非等比缩放时仍正确。
    return glm::transpose(glm::inverse(ToMatrix()));
}

inline void Transform::SetFromMatrix(const glm::mat4& matrix) {
    // glm 为列主序：matrix[3] 是平移列，matrix[0..2] 是旋转+缩放列。
    position = glm::vec3(matrix[3]);

    glm::vec3 c0(matrix[0]);
    glm::vec3 c1(matrix[1]);
    glm::vec3 c2(matrix[2]);

    glm::vec3 extractedScale(glm::length(c0), glm::length(c1), glm::length(c2));
    const float determinant = glm::determinant(glm::mat3(c0, c1, c2));
    if (determinant < 0.0f) {
        extractedScale.x = -extractedScale.x;
    }

    scale = extractedScale;

    glm::mat3 rotationMatrix;
    rotationMatrix[0] = c0 / (extractedScale.x != 0.0f ? extractedScale.x : 1.0f);
    rotationMatrix[1] = c1 / (extractedScale.y != 0.0f ? extractedScale.y : 1.0f);
    rotationMatrix[2] = c2 / (extractedScale.z != 0.0f ? extractedScale.z : 1.0f);
    rotation = glm::normalize(glm::quat_cast(rotationMatrix));
}

} // namespace stringra
