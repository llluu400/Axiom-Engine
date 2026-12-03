#pragma once

#include "stringra/core/Types.h"
#include "stringra/math/Ray.h"
#include "stringra/scene/World.h"

#include <glm/glm.hpp>

#include <cstddef>
#include <memory>
#include <vector>

namespace stringra::physics {

// 物理调试线框顶点（世界空间）。
struct LineVertex {
    glm::vec3 position{0.0f};
    glm::vec3 color{1.0f};
};

struct RayHit {
    bool        hit = false;
    float       distance = 0.0f;
    stringra::EntityId entity = stringra::kInvalidEntityId;
    glm::vec3   point{0.0f};
    glm::vec3   normal{0.0f};
};

// Jolt 物理系统（文档 02 §11）。固定步长 1/60，Dynamic 由物理写 Transform。
class PhysicsSystem {
public:
    struct Desc {
        glm::vec3 gravity{0.0f, -9.81f, 0.0f};
        float     fixedStep = 1.0f / 60.0f;
        int       maxSubSteps = 5;
    };

    explicit PhysicsSystem(stringra::scene::World& world);
    explicit PhysicsSystem(stringra::scene::World& world, const Desc& desc);
    ~PhysicsSystem();

    PhysicsSystem(const PhysicsSystem&) = delete;
    PhysicsSystem& operator=(const PhysicsSystem&) = delete;

    // 累加 delta，按固定步长推进；内部限制最多 maxSubSteps 步防死亡螺旋。
    void Step(float deltaSeconds);

    // 编辑态组件增删/改参数后调用：重建缺失的刚体、移除已不存在的实体。
    void SyncBodiesFromWorld();

    // 渲染插值写回：Dynamic 用 prev/curr 按 alpha ∈ [0,1] 混合。
    void WriteBackTransforms(float alpha);

    void SetDebugDrawEnabled(bool enabled) { debugDrawEnabled_ = enabled; }
    [[nodiscard]] bool IsDebugDrawEnabled() const { return debugDrawEnabled_; }

    [[nodiscard]] std::vector<LineVertex> BuildDebugLines() const;

    [[nodiscard]] RayHit Raycast(const stringra::Ray& ray, float maxDistance,
                                 bool includeTriggers = false) const;

    [[nodiscard]] std::size_t BodyCount() const;
    [[nodiscard]] int StepCount() const;
    [[nodiscard]] float Accumulator() const;
    [[nodiscard]] float FixedStep() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    bool debugDrawEnabled_ = false;
};

} // namespace stringra::physics
