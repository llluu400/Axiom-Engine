#pragma once

namespace stringra::scene {

// 相机参数组件。实际相机姿态 = TransformComponent + CameraComponent。
struct CameraComponent {
    bool  orthographic = false;
    float fovYDeg      = 45.0f;   // 透视 FOV（度）
    float orthoSize    = 10.0f;   // 正交视口半高
    float nearPlane    = 0.1f;
    float farPlane     = 1000.0f;
};

} // namespace stringra::scene
