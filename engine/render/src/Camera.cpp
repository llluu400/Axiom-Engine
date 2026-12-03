#include "stringra/render/Camera.h"

#include <algorithm>
#include <cmath>

namespace stringra::render {

namespace {

glm::vec3 EulerDegreesToDirection(float pitchDeg, float yawDeg) {
    // pitch: X 轴俯仰，正角抬头
    // yaw:   Y 轴偏航，正角右转
    const float pitch = stringra::ToRadians(pitchDeg);
    const float yaw   = stringra::ToRadians(yawDeg);

    const float cp = std::cos(pitch);
    const float sp = std::sin(pitch);
    const float cy = std::cos(yaw);
    const float sy = std::sin(yaw);

    // 约定前方 = -Z（右手系，Y-up）
    // 原始朝向 -Z (0, 0, -1) 经 yaw 绕 Y → (-sin yaw, 0, -cos yaw)
    // 再经 pitch 绕 X → (-sin yaw * cos pitch, sin pitch, -cos yaw * cos pitch)
    return glm::vec3(-sy * cp, sp, -cy * cp);
}

} // namespace

glm::quat Camera::Rotation() const {
    const glm::vec3 pitchAxis(1.0f, 0.0f, 0.0f);
    const glm::vec3 yawAxis  (0.0f, 1.0f, 0.0f);
    const glm::vec3 rollAxis (0.0f, 0.0f, 1.0f);

    glm::quat qPitch = glm::angleAxis(stringra::ToRadians(pitchDeg), pitchAxis);
    glm::quat qYaw   = glm::angleAxis(stringra::ToRadians(yawDeg),   yawAxis);
    glm::quat qRoll  = glm::angleAxis(stringra::ToRadians(rollDeg),  rollAxis);

    // YXZ 顺序：游戏相机常规，yaw 绕世界 Y 不引入倾斜
    return glm::normalize(qYaw * qPitch * qRoll);
}

glm::vec3 Camera::Forward() const { return EulerDegreesToDirection(pitchDeg, yawDeg); }

glm::vec3 Camera::Right() const {
    // 世界空间 +X 右方向；Forward × +Y = Right（右手系）
    return glm::normalize(glm::cross(Forward(), glm::vec3(0.0f, 1.0f, 0.0f)));
}

glm::vec3 Camera::Up() const {
    return glm::normalize(glm::cross(Right(), Forward()));
}

glm::mat4 Camera::ViewMatrix() const {
    return glm::lookAt(position, position + Forward(), Up());
}

glm::mat4 Camera::ProjectionMatrix(float aspectWidthOverHeight) const {
    // aspect = width / height
    aspectWidthOverHeight = std::max(1e-4f, aspectWidthOverHeight);

    if (orthographic) {
        const float halfH = orthoSize * 0.5f;
        const float halfW = halfH * aspectWidthOverHeight;
        return glm::ortho(-halfW, halfW, -halfH, halfH, nearPlane, farPlane);
    }
    return glm::perspective(
        stringra::ToRadians(fovYDeg), aspectWidthOverHeight, nearPlane, farPlane);
}

glm::mat4 Camera::ViewProjectionMatrix(float aspectWidthOverHeight) const {
    return ProjectionMatrix(aspectWidthOverHeight) * ViewMatrix();
}

} // namespace stringra::render
