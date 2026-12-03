#pragma once

#include "stringra/editor_core/Picking.h"
#include "stringra/math/Math.h"

#include <optional>
#include <vector>

namespace stringra::editor {

// Gizmo 的三种操作与坐标系（文档 02 §10.4）。
enum class GizmoMode { Translate, Rotate, Scale };
enum class GizmoSpace { World, Local };
enum class GizmoAxis : std::uint8_t { None, X, Y, Z };

// 吸附步长（AC-11）：平移 0.25m / 旋转 15° / 缩放 0.1。
inline constexpr float kGizmoTranslateSnap = 0.25f;
inline constexpr float kGizmoRotateSnapDeg = 15.0f;
inline constexpr float kGizmoScaleSnap     = 0.1f;

struct GizmoLayout {
    glm::vec3 origin{0.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
    glm::vec3 axis[3] = {glm::vec3(1, 0, 0), glm::vec3(0, 1, 0), glm::vec3(0, 0, 1)};
};

struct GizmoAxisScreen {
    GizmoAxis axis = GizmoAxis::None;
    glm::vec2 start{0.0f};
    glm::vec2 end{0.0f};
    bool      visible = false;
};

[[nodiscard]] GizmoLayout BuildGizmoLayout(const glm::mat4& entityWorld,
                                           GizmoSpace space);

// 世界点 → 视口像素坐标（左上原点，y 向下）。点在相机后方返回 nullopt。
[[nodiscard]] std::optional<glm::vec2> ProjectToScreen(
    const stringra::render::Camera& camera, float aspect,
    const glm::vec3& world, float screenWidth, float screenHeight);

[[nodiscard]] float DistancePointSegment2D(glm::vec2 point,
                                           glm::vec2 a, glm::vec2 b);

// 固定像素长度的屏幕轴（便于绘制与命中）。
[[nodiscard]] std::vector<GizmoAxisScreen> BuildAxisScreens(
    const stringra::render::Camera& camera, float aspect, const GizmoLayout& layout,
    float screenWidth, float screenHeight, float pixelLength = 90.0f);

// 拾取鼠标附近最近的轴；没有命中返回 GizmoAxis::None。
[[nodiscard]] GizmoAxis PickGizmoAxis(
    const stringra::render::Camera& camera, float aspect, const GizmoLayout& layout,
    float screenWidth, float screenHeight, glm::vec2 mouse,
    float pixelRadius = 8.0f);

[[nodiscard]] float SnapScalar(float value, float step);

[[nodiscard]] std::optional<glm::vec3> IntersectRayPlane(
    const PickRay& ray, const glm::vec3& planePoint, const glm::vec3& planeNormal);

// 选择包含 axis 且尽量正对相机的平面法线（viewDirection 为相机→Gizmo 原点）。
[[nodiscard]] glm::vec3 ComputeAxisPlaneNormal(const glm::vec3& axis,
                                               const glm::vec3& viewDirection);

// 沿轴拖拽：返回世界空间位移与轴上的有符号距离。
struct TranslateDragResult {
    glm::vec3 deltaWorld{0.0f};
    float     alongAxis = 0.0f;
};

[[nodiscard]] TranslateDragResult ComputeTranslateDelta(
    const PickRay& ray, const glm::vec3& origin, const glm::vec3& axisWorld,
    const glm::vec3& viewDirection);

// 绕 Gizmo 原点的屏幕角位移（度，-180..180）。
[[nodiscard]] float ComputeScreenAngleDelta(glm::vec2 origin, glm::vec2 from,
                                            glm::vec2 to);

// 缩放拖拽：鼠标沿轴屏幕方向的投影 / 轴像素长度。
[[nodiscard]] float ComputeScaleFactor(glm::vec2 origin, glm::vec2 axisEnd,
                                       glm::vec2 start, glm::vec2 current);

} // namespace stringra::editor
