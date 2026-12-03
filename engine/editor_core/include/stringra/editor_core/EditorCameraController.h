#pragma once

#include "stringra/math/Math.h"
#include "stringra/render/Camera.h"

namespace stringra::editor {

// 轴对齐包围盒：编辑器相机 F 聚焦用。
struct Aabb {
    glm::vec3 min{0.0f};
    glm::vec3 max{0.0f};

    [[nodiscard]] glm::vec3 Center() const { return (min + max) * 0.5f; }
    [[nodiscard]] float     Radius() const {
        const glm::vec3 half = (max - min) * 0.5f;
        return glm::length(half);
    }
};

// 编辑器相机输入快照。由 apps/editor 从 stringra::IInput 填充，
// 使 stringra_editor_core 不依赖 stringra_platform（文档 16.1 的依赖约束）。
struct CameraInputState {
    bool rightMouseDown  = false;
    bool middleMouseDown = false;
    bool leftMouseDown   = false;
    bool altDown         = false;
    bool shiftDown       = false;

    float mouseDeltaX = 0.0f;
    float mouseDeltaY = 0.0f;
    float scrollDelta = 0.0f;

    bool keyW = false, keyA = false, keyS = false, keyD = false;
    bool keyQ = false, keyE = false;
    bool keyFPressed = false;   // 本帧边沿
};

// 编辑器相机：围绕 orbit 目标飞行的混合控制器。
// 状态只有 focus_/distance_/yaw_/pitch_，位置是推导量，便于聚焦与测试。
class EditorCameraController {
public:
    static constexpr float kMinPitchDeg = -89.0f;
    static constexpr float kMaxPitchDeg =  89.0f;
    static constexpr float kMinDistance  = 0.2f;
    static constexpr float kMaxDistance  = 5000.0f;

    void Reset();

    // 每帧调用一次。dt 单位秒；未按住对应鼠标键时忽略鼠标位移。
    void OnInput(const CameraInputState& input, float dt);

    // F 聚焦：把 orbit 目标设为包围盒中心，并按包围球半径拉远。
    void FocusOn(const Aabb& bounds);

    void SetOrbitTarget(const glm::vec3& focus);
    void SetAngles(float yawDeg, float pitchDeg);
    void SetDistance(float distance);

    [[nodiscard]] glm::vec3 Position() const;
    [[nodiscard]] glm::vec3 FocusTarget() const { return focus_; }
    [[nodiscard]] float     YawDeg() const { return yawDeg_; }
    [[nodiscard]] float     PitchDeg() const { return pitchDeg_; }
    [[nodiscard]] float     Distance() const { return distance_; }

    // 供 SceneRenderer 使用的相机 POD（透视）。
    [[nodiscard]] stringra::render::Camera BuildCamera() const;

    [[nodiscard]] glm::vec3 Forward() const;
    [[nodiscard]] glm::vec3 Right() const;

private:
    glm::vec3 focus_{0.0f, 1.0f, 0.0f};
    float     distance_ = 12.0f;
    float     yawDeg_   = 0.0f;
    float     pitchDeg_ = -15.0f;

    // 平滑参数
    static constexpr float kOrbitSensitivity  = 0.45f;   // deg / pixel
    static constexpr float kPanSensitivity    = 0.0015f; // 相对距离
    static constexpr float kFlySpeed          = 6.0f;    // 单位/秒（距离归一化后）
    static constexpr float kZoomStep          = 0.12f;   // 每滚轮单位
};

} // namespace stringra::editor
