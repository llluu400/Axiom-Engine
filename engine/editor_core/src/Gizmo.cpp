#include "stringra/editor_core/Gizmo.h"

#include <algorithm>
#include <cmath>

namespace stringra::editor {

namespace {

constexpr float kEpsilon = 1e-6f;

} // namespace

GizmoLayout BuildGizmoLayout(const glm::mat4& entityWorld, GizmoSpace space) {
    GizmoLayout layout;
    layout.origin = glm::vec3(entityWorld[3]);
    layout.axis[0] = glm::vec3(1.0f, 0.0f, 0.0f);
    layout.axis[1] = glm::vec3(0.0f, 1.0f, 0.0f);
    layout.axis[2] = glm::vec3(0.0f, 0.0f, 1.0f);

    // 从世界矩阵取旋转：先归一化列向量，消除非等比缩放。
    glm::mat3 basis(entityWorld);
    for (int i = 0; i < 3; ++i) {
        if (glm::length(basis[i]) > kEpsilon) basis[i] = glm::normalize(basis[i]);
    }
    layout.rotation = glm::normalize(glm::quat_cast(basis));

    if (space == GizmoSpace::Local) {
        const glm::mat3 rotation(layout.rotation);
        for (int i = 0; i < 3; ++i) layout.axis[i] = rotation * layout.axis[i];
    }
    return layout;
}

std::optional<glm::vec2> ProjectToScreen(const stringra::render::Camera& camera,
                                         float aspect, const glm::vec3& world,
                                         float screenWidth, float screenHeight) {
    const glm::mat4 viewProjection = camera.ViewProjectionMatrix(aspect);
    const glm::vec4 clip = viewProjection * glm::vec4(world, 1.0f);
    if (clip.w <= kEpsilon) return std::nullopt;

    const glm::vec3 ndc = glm::vec3(clip) / clip.w;
    return glm::vec2((ndc.x * 0.5f + 0.5f) * screenWidth,
                     (1.0f - (ndc.y * 0.5f + 0.5f)) * screenHeight);
}

float DistancePointSegment2D(glm::vec2 point, glm::vec2 a, glm::vec2 b) {
    const glm::vec2 ab = b - a;
    const float lengthSquared = glm::dot(ab, ab);
    if (lengthSquared <= kEpsilon) return glm::length(point - a);

    const float t = std::clamp(glm::dot(point - a, ab) / lengthSquared, 0.0f, 1.0f);
    return glm::length(point - (a + ab * t));
}

std::vector<GizmoAxisScreen> BuildAxisScreens(const stringra::render::Camera& camera,
                                              float aspect,
                                              const GizmoLayout& layout,
                                              float screenWidth,
                                              float screenHeight,
                                              float pixelLength) {
    std::vector<GizmoAxisScreen> screens;
    screens.reserve(3);

    const auto origin = ProjectToScreen(camera, aspect, layout.origin,
                                        screenWidth, screenHeight);
    for (int i = 0; i < 3; ++i) {
        GizmoAxisScreen screen;
        screen.axis = static_cast<GizmoAxis>(static_cast<std::uint8_t>(GizmoAxis::X) + i);
        if (origin.has_value()) {
            const glm::vec3 endWorld = layout.origin + layout.axis[i];
            const auto end = ProjectToScreen(camera, aspect, endWorld,
                                             screenWidth, screenHeight);
            if (end.has_value()) {
                glm::vec2 direction = *end - *origin;
                const float length = glm::length(direction);
                if (length > kEpsilon) {
                    direction /= length;
                    screen.start  = *origin;
                    screen.end    = *origin + direction * pixelLength;
                    screen.visible = true;
                }
            }
        }
        screens.push_back(screen);
    }
    return screens;
}

GizmoAxis PickGizmoAxis(const stringra::render::Camera& camera, float aspect,
                        const GizmoLayout& layout, float screenWidth,
                        float screenHeight, glm::vec2 mouse, float pixelRadius) {
    const auto screens = BuildAxisScreens(camera, aspect, layout, screenWidth,
                                          screenHeight);
    GizmoAxis bestAxis = GizmoAxis::None;
    float bestDistance = pixelRadius;
    for (const auto& screen : screens) {
        if (!screen.visible) continue;
        const float distance = DistancePointSegment2D(mouse, screen.start, screen.end);
        if (distance <= bestDistance) {
            bestDistance = distance;
            bestAxis = screen.axis;
        }
    }
    return bestAxis;
}

float SnapScalar(float value, float step) {
    if (step <= kEpsilon) return value;
    return std::round(value / step) * step;
}

std::optional<glm::vec3> IntersectRayPlane(const PickRay& ray,
                                           const glm::vec3& planePoint,
                                           const glm::vec3& planeNormal) {
    const glm::vec3 normal = glm::normalize(planeNormal);
    const float denominator = glm::dot(ray.direction, normal);
    if (std::abs(denominator) <= kEpsilon) return std::nullopt;

    const float t = glm::dot(planePoint - ray.origin, normal) / denominator;
    if (t < 0.0f) return std::nullopt;
    return ray.origin + ray.direction * t;
}

glm::vec3 ComputeAxisPlaneNormal(const glm::vec3& axis, const glm::vec3& viewDirection) {
    glm::vec3 normal = glm::cross(axis, glm::cross(axis, viewDirection));
    if (glm::length(normal) <= kEpsilon) {
        // 轴几乎与视线平行：退化为与轴垂直的任意方向。
        const glm::vec3 fallback = std::abs(axis.y) < 0.9f
            ? glm::vec3(0.0f, 1.0f, 0.0f)
            : glm::vec3(1.0f, 0.0f, 0.0f);
        normal = glm::cross(axis, fallback);
    }
    return glm::normalize(normal);
}

TranslateDragResult ComputeTranslateDelta(const PickRay& ray,
                                          const glm::vec3& origin,
                                          const glm::vec3& axisWorld,
                                          const glm::vec3& viewDirection) {
    TranslateDragResult result;
    const glm::vec3 axis = glm::normalize(axisWorld);
    const glm::vec3 planeNormal = ComputeAxisPlaneNormal(axis, viewDirection);
    const auto hit = IntersectRayPlane(ray, origin, planeNormal);
    if (!hit.has_value()) return result;

    result.alongAxis = glm::dot(*hit - origin, axis);
    result.deltaWorld = axis * result.alongAxis;
    return result;
}

float ComputeScreenAngleDelta(glm::vec2 origin, glm::vec2 from, glm::vec2 to) {
    const glm::vec2 a = from - origin;
    const glm::vec2 b = to - origin;
    if (glm::length(a) <= kEpsilon || glm::length(b) <= kEpsilon) return 0.0f;

    const float angleFrom = std::atan2(a.y, a.x);
    const float angleTo   = std::atan2(b.y, b.x);
    float delta = glm::degrees(angleTo - angleFrom);
    while (delta > 180.0f) delta -= 360.0f;
    while (delta < -180.0f) delta += 360.0f;
    return delta;
}

float ComputeScaleFactor(glm::vec2 origin, glm::vec2 axisEnd, glm::vec2 start,
                         glm::vec2 current) {
    const glm::vec2 axis = axisEnd - origin;
    const float axisLength = glm::length(axis);
    if (axisLength <= kEpsilon) return 1.0f;

    const glm::vec2 direction = axis / axisLength;
    const float along = glm::dot(current - start, direction);
    return std::max(0.01f, 1.0f + along / axisLength);
}

} // namespace stringra::editor
