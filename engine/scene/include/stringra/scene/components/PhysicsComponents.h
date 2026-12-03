#pragma once

#include <glm/glm.hpp>

#include <cstdint>

namespace stringra::scene {

// 刚体运动类型（文档 02 §11）。
enum class BodyMotionType : std::uint8_t {
    Static = 0,
    Kinematic,
    Dynamic,
};

// 碰撞体形状（MVP 只支持 Box/Sphere/Capsule）。
enum class ColliderShape : std::uint8_t {
    Box = 0,
    Sphere,
    Capsule,
};

// 刚体参数。与 ColliderComponent 成对使用；缺 Collider 时物理系统跳过该实体。
struct RigidBodyComponent {
    BodyMotionType motion     = BodyMotionType::Static;
    float          mass       = 1.0f;
    float          friction   = 0.5f;
    float          restitution = 0.0f;
    bool           useGravity = true;
};

// 碰撞体参数。静态实体默认 Box(0.5)，动态球用 Sphere(radius)。
struct ColliderComponent {
    ColliderShape shape      = ColliderShape::Box;
    glm::vec3     halfExtents{0.5f, 0.5f, 0.5f};
    float         radius     = 0.5f;
    float         height     = 1.0f;  // Capsule 圆柱段高度（不含两端半球）
    glm::vec3     offset{0.0f};
    bool          isTrigger  = false;
};

} // namespace stringra::scene
