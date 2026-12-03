#pragma once

#include "stringra/math/Math.h"

namespace stringra::render {

// 相机 POD：世界空间位置 + 局部朝向（欧拉角或四元数）+ 投影参数。
// 右手系、Y-up、-Z 向前（与引擎坐标系一致）。
struct Camera {
    glm::vec3 position{0.0f, 1.5f, 5.0f};

    // 局部旋转：pitch(X) / yaw(Y) / roll(Z)，单位度。
    // 默认看向 -Z（前方）。
    float pitchDeg = 0.0f;
    float yawDeg   = 0.0f;
    float rollDeg  = 0.0f;

    bool  orthographic = false;
    float fovYDeg      = 45.0f;   // 透视：垂直 FOV
    float orthoSize    = 10.0f;   // 正交：Y 方向的覆盖高度
    float nearPlane    = 0.1f;
    float farPlane     = 1000.0f;

    [[nodiscard]] glm::quat Rotation() const;
    [[nodiscard]] glm::vec3 Forward() const;  // -Z 方向（前方）
    [[nodiscard]] glm::vec3 Right()   const;  // +X
    [[nodiscard]] glm::vec3 Up()      const;  // +Y

    [[nodiscard]] glm::mat4 ViewMatrix()  const;
    [[nodiscard]] glm::mat4 ProjectionMatrix(float aspectWidthOverHeight) const;
    [[nodiscard]] glm::mat4 ViewProjectionMatrix(float aspectWidthOverHeight) const;
};

} // namespace stringra::render
