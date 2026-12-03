#include "stringra/physics/PhysicsSystem.h"

#include "stringra/core/Log.h"
#include "stringra/core/Uuid.h"
#include "stringra/scene/components/Hierarchy.h"
#include "stringra/scene/components/PhysicsComponents.h"
#include "stringra/scene/components/TransformComponent.h"

#include <Jolt/Jolt.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemSingleThreaded.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/Body/MotionQuality.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/ObjectLayer.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <unordered_map>

namespace stringra::physics {

using stringra::scene::BodyMotionType;
using stringra::scene::ColliderShape;

namespace {

// ---------------------------------------------------------------------------
// Jolt 全局注册：进程内引用计数，反复 Play/Stop 不重复注册（AC-29）。
// ---------------------------------------------------------------------------
std::mutex gJoltMutex;
int        gJoltRefs = 0;

void JoltTraceImpl(const char* format, ...) {
    char buffer[512];
    va_list args;
    va_start(args, format);
    std::vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);
    STRINGRA_LOG_WARN("physics", "Jolt: {}", buffer);
}

void AcquireJolt() {
    std::lock_guard<std::mutex> lock(gJoltMutex);
    if (gJoltRefs++ != 0) return;
    JPH::RegisterDefaultAllocator();
    JPH::Trace = JoltTraceImpl;
    JPH::Factory::sInstance = new JPH::Factory();
    JPH::RegisterTypes();
}

void ReleaseJolt() {
    std::lock_guard<std::mutex> lock(gJoltMutex);
    if (gJoltRefs == 0) return;
    if (--gJoltRefs != 0) return;
    JPH::UnregisterTypes();
    delete JPH::Factory::sInstance;
    JPH::Factory::sInstance = nullptr;
}

// 保证 Jolt 全局注册先于 TempAllocator/JobSystem/PhysicsSystem 成员构造。
struct JoltRuntimeGuard {
    JoltRuntimeGuard() { AcquireJolt(); }
    ~JoltRuntimeGuard() { ReleaseJolt(); }
    JoltRuntimeGuard(const JoltRuntimeGuard&) = delete;
    JoltRuntimeGuard& operator=(const JoltRuntimeGuard&) = delete;
};

namespace Layers {
constexpr JPH::ObjectLayer NON_MOVING = 0;
constexpr JPH::ObjectLayer MOVING     = 1;
constexpr JPH::ObjectLayer NUM_LAYERS = 2;
} // namespace Layers

namespace BroadPhaseLayers {
constexpr JPH::BroadPhaseLayer NON_MOVING(0);
constexpr JPH::BroadPhaseLayer MOVING(1);
constexpr JPH::uint NUM_LAYERS = 2;
} // namespace BroadPhaseLayers

class BPLayerInterfaceImpl final : public JPH::BroadPhaseLayerInterface {
public:
    BPLayerInterfaceImpl() {
        objectToBroadPhase_[Layers::NON_MOVING] = BroadPhaseLayers::NON_MOVING;
        objectToBroadPhase_[Layers::MOVING]     = BroadPhaseLayers::MOVING;
    }
    JPH::uint GetNumBroadPhaseLayers() const override {
        return BroadPhaseLayers::NUM_LAYERS;
    }
    JPH::BroadPhaseLayer GetBroadPhaseLayer(JPH::ObjectLayer layer) const override {
        return objectToBroadPhase_[layer];
    }
#if defined(JPH_EXTERNAL_PROFILE) || defined(JPH_PROFILE_ENABLED)
    const char* GetBroadPhaseLayerName(JPH::BroadPhaseLayer layer) const override {
        return layer == BroadPhaseLayers::NON_MOVING ? "NON_MOVING" : "MOVING";
    }
#endif

private:
    JPH::BroadPhaseLayer objectToBroadPhase_[Layers::NUM_LAYERS];
};

class ObjectVsBroadPhaseLayerFilterImpl final : public JPH::ObjectVsBroadPhaseLayerFilter {
public:
    bool ShouldCollide(JPH::ObjectLayer layer, JPH::BroadPhaseLayer broadPhase) const override {
        switch (layer) {
            case Layers::NON_MOVING:
                return broadPhase == BroadPhaseLayers::MOVING;
            case Layers::MOVING:
                return true;
            default:
                return false;
        }
    }
};

class ObjectLayerPairFilterImpl final : public JPH::ObjectLayerPairFilter {
public:
    bool ShouldCollide(JPH::ObjectLayer a, JPH::ObjectLayer b) const override {
        switch (a) {
            case Layers::NON_MOVING:
                return b == Layers::MOVING;
            case Layers::MOVING:
                return true;
            default:
                return false;
        }
    }
};

// ---------------------------------------------------------------------------
// 数学转换
// ---------------------------------------------------------------------------
JPH::Vec3 ToJoltVec3(const glm::vec3& v) { return JPH::Vec3(v.x, v.y, v.z); }
JPH::RVec3 ToJoltRVec3(const glm::vec3& v) { return JPH::RVec3(v.x, v.y, v.z); }
JPH::Quat ToJoltQuat(const glm::quat& q) { return JPH::Quat(q.x, q.y, q.z, q.w); }

glm::vec3 FromJoltVec3(const JPH::Vec3& v) { return glm::vec3(v.GetX(), v.GetY(), v.GetZ()); }
glm::vec3 FromJoltRVec3(const JPH::RVec3& v) {
    return glm::vec3(static_cast<float>(v.GetX()),
                     static_cast<float>(v.GetY()),
                     static_cast<float>(v.GetZ()));
}
glm::quat FromJoltQuat(const JPH::Quat& q) {
    return glm::normalize(glm::quat(q.GetW(), q.GetX(), q.GetY(), q.GetZ()));
}

// 沿父链拼接世界矩阵（与编辑器 RenderWorld 的约定一致）。
glm::mat4 ComputeWorldMatrix(stringra::scene::World& world, stringra::scene::Entity entity) {
    glm::mat4 local(1.0f);
    if (auto* t = entity.Get<stringra::scene::TransformComponent>()) {
        local = t->LocalMatrix();
    }
    auto parent = world.GetParent(entity);
    if (parent.IsValid()) {
        return ComputeWorldMatrix(world, parent) * local;
    }
    return local;
}

float ColumnScale(const glm::mat4& m, int column) {
    return glm::length(glm::vec3(m[column]));
}

void AppendCircle(std::vector<LineVertex>& out, const glm::vec3& center,
                  const glm::quat& rotation, glm::vec3 axisA, glm::vec3 axisB,
                  float radius, const glm::vec3& color, int segments = 24) {
    axisA = rotation * axisA;
    axisB = rotation * axisB;
    for (int i = 0; i < segments; ++i) {
        const float a0 = static_cast<float>(i) * 6.2831853f / static_cast<float>(segments);
        const float a1 = static_cast<float>(i + 1) * 6.2831853f / static_cast<float>(segments);
        const glm::vec3 p0 = center + (axisA * std::cos(a0) + axisB * std::sin(a0)) * radius;
        const glm::vec3 p1 = center + (axisA * std::cos(a1) + axisB * std::sin(a1)) * radius;
        out.push_back({p0, color});
        out.push_back({p1, color});
    }
}

} // namespace

// ===========================================================================
// Impl
// ===========================================================================
struct PhysicsSystem::Impl {
    struct BodyRecord {
        JPH::BodyID   id;
        stringra::EntityId   uuid = stringra::kInvalidEntityId;
        BodyMotionType motion = BodyMotionType::Static;
        ColliderShape  shape = ColliderShape::Box;
        glm::vec3      halfExtents{0.5f};
        float          radius = 0.5f;
        float          height = 1.0f;
        bool           trigger = false;

        glm::vec3 prevPosition{0.0f};
        glm::vec3 position{0.0f};
        glm::quat prevRotation{1.0f, 0.0f, 0.0f, 0.0f};
        glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
    };

    Impl(stringra::scene::World& w, const Desc& d)
        : world(&w), desc(d), jobs(2048) {
        system.Init(4096, 0, 4096, 4096,
                    broadPhaseLayerInterface, objectVsBroadPhaseLayerFilter,
                    objectLayerPairFilter);
        system.SetGravity(ToJoltVec3(desc.gravity));
    }

    ~Impl() {
        JPH::BodyInterface& bodies = system.GetBodyInterfaceNoLock();
        for (auto& [uuid, record] : records) {
            (void)uuid;
            if (!record.id.IsInvalid()) bodies.RemoveBody(record.id);
        }
        records.clear();
    }

    stringra::scene::World* world = nullptr;
    Desc              desc;
    JoltRuntimeGuard  joltGuard;
    JPH::TempAllocatorImpl tempAllocator{10 * 1024 * 1024};
    JPH::JobSystemSingleThreaded jobs;
    BPLayerInterfaceImpl broadPhaseLayerInterface;
    ObjectVsBroadPhaseLayerFilterImpl objectVsBroadPhaseLayerFilter;
    ObjectLayerPairFilterImpl objectLayerPairFilter;
    JPH::PhysicsSystem system;

    std::unordered_map<stringra::EntityId, BodyRecord> records;
    std::unordered_map<JPH::uint32, stringra::EntityId> bodyIndexToUuid;
    std::unordered_map<JPH::uint32, bool>         bodySensors;

    float accumulator = 0.0f;
    int   stepCount = 0;

    void SyncKinematicTargets() {
        JPH::BodyInterface& bodies = system.GetBodyInterfaceNoLock();
        for (auto& [uuid, record] : records) {
            if (record.motion != BodyMotionType::Kinematic &&
                record.motion != BodyMotionType::Static) {
                continue;
            }
            auto entity = world->FindByUUID(uuid);
            if (!entity.IsValid()) continue;
            const glm::mat4 m = ComputeWorldMatrix(*world, entity);
            const glm::vec3 position = glm::vec3(m[3]);
            const glm::quat rotation = glm::normalize(glm::quat_cast(glm::mat3(m)));
            bodies.SetPositionAndRotation(record.id, ToJoltRVec3(position),
                                          ToJoltQuat(rotation), JPH::EActivation::DontActivate);
        }
    }
};

// ===========================================================================
// 公共接口
// ===========================================================================
PhysicsSystem::PhysicsSystem(stringra::scene::World& world) : PhysicsSystem(world, Desc()) {}

PhysicsSystem::PhysicsSystem(stringra::scene::World& world, const Desc& desc)
    : impl_(std::make_unique<Impl>(world, desc)) {}

PhysicsSystem::~PhysicsSystem() = default;

void PhysicsSystem::SyncBodiesFromWorld() {
    auto& impl = *impl_;
    JPH::BodyInterface& bodies = impl.system.GetBodyInterfaceNoLock();

    std::unordered_map<stringra::EntityId, bool> seen;
    auto view = impl.world->Registry().view<stringra::scene::RigidBodyComponent,
                                            stringra::scene::ColliderComponent>();

    for (auto handle : view) {
        const auto& uuidComp = impl.world->Registry().get<stringra::scene::UuidComponent>(handle);
        const stringra::EntityId uuid = uuidComp.uuid;
        seen[uuid] = true;

        auto* body = impl.world->Registry().try_get<stringra::scene::RigidBodyComponent>(handle);
        auto* collider = impl.world->Registry().try_get<stringra::scene::ColliderComponent>(handle);
        if (body == nullptr || collider == nullptr) continue;

        if (impl.records.find(uuid) != impl.records.end()) {
            bodies.SetFriction(impl.records[uuid].id, std::max(0.0f, body->friction));
            bodies.SetRestitution(impl.records[uuid].id, std::max(0.0f, body->restitution));
            continue;
        }

        stringra::scene::Entity entity{handle, uuid, impl.world};
        const glm::mat4 m = ComputeWorldMatrix(*impl.world, entity);
        const glm::vec3 scale{ColumnScale(m, 0), ColumnScale(m, 1), ColumnScale(m, 2)};
        const float maxScale = std::max({std::abs(scale.x), std::abs(scale.y), std::abs(scale.z)});
        const glm::quat rotation = glm::normalize(glm::quat_cast(glm::mat3(m)));
        const glm::vec3 basePosition = glm::vec3(m[3]);
        const glm::vec3 offset = glm::vec3(m * glm::vec4(collider->offset, 1.0f)) - basePosition;
        const glm::vec3 position = basePosition + offset;

        glm::vec3 halfExtents = glm::abs(collider->halfExtents) * glm::abs(scale);
        halfExtents = glm::max(halfExtents, glm::vec3(0.05f));
        const float radius = std::max(0.01f, std::abs(collider->radius) * maxScale);
        const float cylinderHalfHeight =
            std::max(0.01f, std::abs(collider->height) * 0.5f * std::abs(scale.y));

        JPH::Ref<JPH::Shape> shape;
        switch (collider->shape) {
            case ColliderShape::Box:
                shape = new JPH::BoxShape(ToJoltVec3(halfExtents));
                break;
            case ColliderShape::Sphere:
                shape = new JPH::SphereShape(radius);
                break;
            case ColliderShape::Capsule:
                shape = new JPH::CapsuleShape(cylinderHalfHeight, radius);
                break;
        }
        if (shape == nullptr) continue;

        JPH::EMotionType motion = JPH::EMotionType::Static;
        JPH::ObjectLayer layer = Layers::NON_MOVING;
        if (body->motion == BodyMotionType::Dynamic) {
            motion = JPH::EMotionType::Dynamic;
            layer = Layers::MOVING;
        } else if (body->motion == BodyMotionType::Kinematic) {
            motion = JPH::EMotionType::Kinematic;
            layer = Layers::MOVING;
        }

        JPH::BodyCreationSettings settings(shape.GetPtr(), ToJoltRVec3(position),
                                           ToJoltQuat(rotation), motion, layer);
        settings.mUserData = uuid;
        settings.mFriction = std::max(0.0f, body->friction);
        settings.mRestitution = std::max(0.0f, body->restitution);
        settings.mGravityFactor = body->useGravity ? 1.0f : 0.0f;
        settings.mIsSensor = collider->isTrigger;
        settings.mAllowSleeping = true;
        if (motion == JPH::EMotionType::Dynamic) {
            settings.mMotionQuality = JPH::EMotionQuality::LinearCast;
            settings.mOverrideMassProperties =
                JPH::EOverrideMassProperties::CalculateInertia;
            settings.mMassPropertiesOverride.mMass = std::max(0.001f, body->mass);
        }

        const JPH::BodyID id = bodies.CreateAndAddBody(settings, JPH::EActivation::Activate);
        if (id.IsInvalid()) {
            STRINGRA_LOG_ERROR("physics", "failed to create body for entity {}", stringra::ToHexId(uuid));
            continue;
        }

        Impl::BodyRecord record;
        record.id = id;
        record.uuid = uuid;
        record.motion = body->motion;
        record.shape = collider->shape;
        record.halfExtents = halfExtents;
        record.radius = radius;
        record.height = collider->height;
        record.trigger = collider->isTrigger;
        record.prevPosition = position;
        record.position = position;
        record.prevRotation = rotation;
        record.rotation = rotation;
        impl.records.emplace(uuid, record);
        impl.bodyIndexToUuid[id.GetIndex()] = uuid;
        impl.bodySensors[id.GetIndex()] = collider->isTrigger;
    }

    // 移除已不存在（或已移除 RigidBody/Collider）的刚体。
    for (auto it = impl.records.begin(); it != impl.records.end();) {
        if (seen.find(it->first) != seen.end()) {
            ++it;
            continue;
        }
        const JPH::uint32 index = it->second.id.GetIndex();
        bodies.RemoveBody(it->second.id);
        impl.bodyIndexToUuid.erase(index);
        impl.bodySensors.erase(index);
        it = impl.records.erase(it);
    }

    impl.system.OptimizeBroadPhase();
}

void PhysicsSystem::Step(float deltaSeconds) {
    auto& impl = *impl_;
    if (deltaSeconds <= 0.0f) return;

    const float fixed = std::max(1.0e-4f, impl.desc.fixedStep);
    impl.accumulator += deltaSeconds;

    const float maxAccumulator = fixed * static_cast<float>(std::max(1, impl.desc.maxSubSteps));
    if (impl.accumulator > maxAccumulator) {
        STRINGRA_LOG_WARN("physics", "delta too large ({:.3f}s), clamping to {} steps",
                    deltaSeconds, impl.desc.maxSubSteps);
        impl.accumulator = maxAccumulator;
    }

    JPH::BodyInterface& bodies = impl.system.GetBodyInterfaceNoLock();
    while (impl.accumulator >= fixed) {
        impl.SyncKinematicTargets();

        for (auto& [uuid, record] : impl.records) {
            (void)uuid;
            if (record.motion != BodyMotionType::Dynamic) continue;
            record.prevPosition = record.position;
            record.prevRotation = record.rotation;
        }

        impl.system.Update(fixed, 1, &impl.tempAllocator, &impl.jobs);
        ++impl.stepCount;

        for (auto& [uuid, record] : impl.records) {
            (void)uuid;
            if (record.motion != BodyMotionType::Dynamic) continue;
            JPH::RVec3 position;
            JPH::Quat rotation;
            bodies.GetPositionAndRotation(record.id, position, rotation);
            record.position = FromJoltRVec3(position);
            record.rotation = FromJoltQuat(rotation);
        }

        impl.accumulator -= fixed;
    }
}

void PhysicsSystem::WriteBackTransforms(float alpha) {
    auto& impl = *impl_;
    const float t = std::clamp(alpha, 0.0f, 1.0f);
    for (auto& [uuid, record] : impl.records) {
        (void)uuid;
        if (record.motion != BodyMotionType::Dynamic) continue;
        auto entity = impl.world->FindByUUID(uuid);
        if (!entity.IsValid()) continue;
        auto* transform = entity.Get<stringra::scene::TransformComponent>();
        if (transform == nullptr) continue;
        transform->position = glm::mix(record.prevPosition, record.position, t);
        transform->rotation = glm::normalize(
            glm::slerp(record.prevRotation, record.rotation, t));
    }
}

std::vector<LineVertex> PhysicsSystem::BuildDebugLines() const {
    std::vector<LineVertex> lines;
    if (!debugDrawEnabled_) return lines;

    for (const auto& [uuid, record] : impl_->records) {
        (void)uuid;
        glm::vec3 color(0.55f, 0.55f, 0.55f);
        if (record.motion == BodyMotionType::Dynamic) color = glm::vec3(0.30f, 1.0f, 0.35f);
        if (record.motion == BodyMotionType::Kinematic) color = glm::vec3(0.30f, 0.65f, 1.0f);
        if (record.trigger) color = glm::vec3(1.0f, 0.30f, 0.25f);

        const glm::vec3 center = record.position;
        const glm::quat rotation = record.rotation;
        if (record.shape == ColliderShape::Box) {
            glm::vec3 corners[8];
            const glm::vec3 h = record.halfExtents;
            int index = 0;
            for (int sx : {-1, 1}) {
                for (int sy : {-1, 1}) {
                    for (int sz : {-1, 1}) {
                        corners[index++] = center + rotation * glm::vec3(
                            static_cast<float>(sx) * h.x,
                            static_cast<float>(sy) * h.y,
                            static_cast<float>(sz) * h.z);
                    }
                }
            }
            static const int edges[12][2] = {
                {0, 1}, {1, 3}, {3, 2}, {2, 0},
                {4, 5}, {5, 7}, {7, 6}, {6, 4},
                {0, 4}, {1, 5}, {2, 6}, {3, 7},
            };
            for (const auto& edge : edges) {
                lines.push_back({corners[edge[0]], color});
                lines.push_back({corners[edge[1]], color});
            }
        } else {
            AppendCircle(lines, center, rotation, glm::vec3(1, 0, 0), glm::vec3(0, 1, 0),
                         record.radius, color);
            AppendCircle(lines, center, rotation, glm::vec3(0, 1, 0), glm::vec3(0, 0, 1),
                         record.radius, color);
            AppendCircle(lines, center, rotation, glm::vec3(1, 0, 0), glm::vec3(0, 0, 1),
                         record.radius, color);
            if (record.shape == ColliderShape::Capsule) {
                const float half = record.height * 0.5f;
                const glm::vec3 up = rotation * glm::vec3(0, 1, 0);
                const glm::vec3 p0 = center - up * half;
                const glm::vec3 p1 = center + up * half;
                for (int i = 0; i < 8; ++i) {
                    const float angle = static_cast<float>(i) * 6.2831853f / 8.0f;
                    const glm::vec3 radial =
                        rotation * glm::vec3(std::cos(angle), 0.0f, std::sin(angle)) *
                        record.radius;
                    lines.push_back({p0 + radial, color});
                    lines.push_back({p1 + radial, color});
                }
            }
        }
    }
    return lines;
}

RayHit PhysicsSystem::Raycast(const stringra::Ray& ray, float maxDistance,
                              bool includeTriggers) const {
    RayHit result;
    if (maxDistance <= 0.0f) return result;

    const float directionLength = glm::length(ray.direction);
    if (directionLength < 1.0e-8f) return result;
    const glm::vec3 direction = ray.direction / directionLength;

    const JPH::RRayCast cast(ToJoltRVec3(ray.origin),
                             ToJoltVec3(direction * maxDistance));
    JPH::RayCastResult hit;
    if (!impl_->system.GetNarrowPhaseQuery().CastRay(cast, hit)) {
        return result;
    }

    const auto uuidIt = impl_->bodyIndexToUuid.find(hit.mBodyID.GetIndex());
    if (uuidIt == impl_->bodyIndexToUuid.end()) return result;

    if (!includeTriggers) {
        const auto sensorIt = impl_->bodySensors.find(hit.mBodyID.GetIndex());
        if (sensorIt != impl_->bodySensors.end() && sensorIt->second) {
            return result;
        }
    }

    result.hit = true;
    result.distance = hit.mFraction * maxDistance;
    result.entity = uuidIt->second;
    result.point = ray.origin + direction * result.distance;
    result.normal = -direction;
    return result;
}

std::size_t PhysicsSystem::BodyCount() const { return impl_->records.size(); }
int PhysicsSystem::StepCount() const { return impl_->stepCount; }
float PhysicsSystem::Accumulator() const { return impl_->accumulator; }
float PhysicsSystem::FixedStep() const { return impl_->desc.fixedStep; }

} // namespace stringra::physics
