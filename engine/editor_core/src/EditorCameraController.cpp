#include "stringra/editor_core/EditorCameraController.h"

#include <algorithm>
#include <cmath>

namespace stringra::editor {

namespace {

// 与 render::Camera::Forward() 完全一致的朝向公式（YXZ，前方 = -Z）。
glm::vec3 DirectionFromAngles(float pitchDeg, float yawDeg) {
    const float pitch = stringra::ToRadians(pitchDeg);
    const float yaw   = stringra::ToRadians(yawDeg);
    const float cp = std::cos(pitch);
    const float sp = std::sin(pitch);
    const float cy = std::cos(yaw);
    const float sy = std::sin(yaw);
    return glm::vec3(-sy * cp, sp, -cy * cp);
}

} // namespace

void EditorCameraController::Reset() {
    focus_    = glm::vec3(0.0f, 1.0f, 0.0f);
    distance_ = 12.0f;
    yawDeg_   = 0.0f;
    pitchDeg_ = -15.0f;
}

glm::vec3 EditorCameraController::Forward() const {
    return DirectionFromAngles(pitchDeg_, yawDeg_);
}

glm::vec3 EditorCameraController::Right() const {
    const glm::vec3 right = glm::cross(Forward(), glm::vec3(0.0f, 1.0f, 0.0f));
    const float len = glm::length(right);
    return len > 1e-6f ? right / len : glm::vec3(1.0f, 0.0f, 0.0f);
}

glm::vec3 EditorCameraController::Position() const {
    return focus_ - Forward() * distance_;
}

void EditorCameraController::SetOrbitTarget(const glm::vec3& focus) { focus_ = focus; }
void EditorCameraController::SetAngles(float yawDeg, float pitchDeg) {
    yawDeg_   = yawDeg;
    pitchDeg_ = std::clamp(pitchDeg, kMinPitchDeg, kMaxPitchDeg);
}
void EditorCameraController::SetDistance(float distance) {
    distance_ = std::clamp(distance, kMinDistance, kMaxDistance);
}

void EditorCameraController::FocusOn(const Aabb& bounds) {
    focus_    = bounds.Center();
    distance_ = std::clamp(std::max(bounds.Radius() * 2.5f, 1.5f),
                           kMinDistance, kMaxDistance);
}

void EditorCameraController::OnInput(const CameraInputState& in, float dt) {
    dt = std::clamp(dt, 0.0f, 0.1f);

    // ---- Alt + LMB：环绕 ----
    if (in.leftMouseDown && in.altDown) {
        yawDeg_   += in.mouseDeltaX * kOrbitSensitivity;
        pitchDeg_ -= in.mouseDeltaY * kOrbitSensitivity;
        pitchDeg_  = std::clamp(pitchDeg_, kMinPitchDeg, kMaxPitchDeg);
    }

    // ---- MMB：平移 orbit 目标 ----
    if (in.middleMouseDown) {
        const float scale = distance_ * kPanSensitivity;
        focus_ -= Right() * (in.mouseDeltaX * scale);
        focus_ += glm::vec3(0.0f, 1.0f, 0.0f) * (in.mouseDeltaY * scale);
    }

    // ---- 滚轮：推拉距离 ----
    if (in.scrollDelta != 0.0f) {
        const float factor = std::exp(-in.scrollDelta * kZoomStep);
        distance_ = std::clamp(distance_ * factor, kMinDistance, kMaxDistance);
    }

    // ---- RMB + WASD/QE：飞行（焦点与包围距离同步移动）----
    if (in.rightMouseDown) {
        const float speed = kFlySpeed * dt * (in.shiftDown ? 3.0f : 1.0f);
        glm::vec3 move{0.0f};
        if (in.keyW) move += Forward();
        if (in.keyS) move -= Forward();
        if (in.keyD) move += Right();
        if (in.keyA) move -= Right();
        if (in.keyE) move += glm::vec3(0.0f, 1.0f, 0.0f);
        if (in.keyQ) move -= glm::vec3(0.0f, 1.0f, 0.0f);
        focus_ += move * speed;
    }
}

stringra::render::Camera EditorCameraController::BuildCamera() const {
    stringra::render::Camera camera;
    camera.position = Position();
    camera.pitchDeg = pitchDeg_;
    camera.yawDeg   = yawDeg_;
    camera.rollDeg  = 0.0f;
    return camera;
}

} // namespace stringra::editor
