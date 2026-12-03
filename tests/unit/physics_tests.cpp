#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "stringra/physics/PhysicsSystem.h"
#include "stringra/scene/World.h"
#include "stringra/scene/components/PhysicsComponents.h"
#include "stringra/scene/components/TransformComponent.h"

#include <glm/glm.hpp>

using stringra::scene::BodyMotionType;
using stringra::scene::ColliderComponent;
using stringra::scene::ColliderShape;
using stringra::scene::RigidBodyComponent;
using stringra::scene::TransformComponent;
using stringra::scene::World;

namespace {

stringra::scene::Entity AddBody(World& world, std::string name, BodyMotionType motion,
                          ColliderShape shape, glm::vec3 position) {
    auto entity = world.CreateEntity(std::move(name));
    TransformComponent transform;
    transform.position = position;
    entity.Add<TransformComponent>() = transform;

    RigidBodyComponent body;
    body.motion = motion;
    body.mass = motion == BodyMotionType::Dynamic ? 1.0f : 0.0f;
    entity.Add<RigidBodyComponent>() = body;

    ColliderComponent collider;
    collider.shape = shape;
    collider.halfExtents = glm::vec3(5.0f, 0.5f, 5.0f);
    collider.radius = 0.5f;
    entity.Add<ColliderComponent>() = collider;
    return entity;
}

} // namespace

TEST_CASE("Physics: dynamic sphere falls and rests on static box", "[physics]") {
    World world;
    auto ground = AddBody(world, "Ground", BodyMotionType::Static, ColliderShape::Box,
                          glm::vec3(0.0f, -0.5f, 0.0f));
    auto sphere = AddBody(world, "Sphere", BodyMotionType::Dynamic, ColliderShape::Sphere,
                          glm::vec3(0.0f, 5.0f, 0.0f));

    stringra::physics::PhysicsSystem physics(world);
    physics.SyncBodiesFromWorld();
    REQUIRE(physics.BodyCount() == 2);

    for (int i = 0; i < 360; ++i) {
        physics.Step(1.0f / 60.0f);
        physics.WriteBackTransforms(1.0f);
    }

    auto* transform = sphere.Get<TransformComponent>();
    REQUIRE(transform != nullptr);
    // 地面顶面 y=0，球半径 0.5，静止中心应接近 0.5。
    CHECK(transform->position.y == Catch::Approx(0.5f).margin(0.10f));
    CHECK(transform->position.y < 5.0f);

    auto* groundTransform = ground.Get<TransformComponent>();
    CHECK(groundTransform->position.y == Catch::Approx(-0.5f).margin(0.01f));
}

TEST_CASE("Physics: raycast hits and misses", "[physics]") {
    World world;
    auto ground = AddBody(world, "Ground", BodyMotionType::Static, ColliderShape::Box,
                          glm::vec3(0.0f, -0.5f, 0.0f));
    stringra::physics::PhysicsSystem physics(world);
    physics.SyncBodiesFromWorld();

    stringra::Ray down;
    down.origin = glm::vec3(2.0f, 3.0f, 3.0f);
    down.direction = glm::vec3(0.0f, -1.0f, 0.0f);
    auto hit = physics.Raycast(down, 10.0f);
    REQUIRE(hit.hit);
    CHECK(hit.entity == ground.uuid);
    CHECK(hit.distance == Catch::Approx(3.0f).margin(0.05f));

    stringra::Ray up;
    up.origin = glm::vec3(2.0f, 3.0f, 3.0f);
    up.direction = glm::vec3(0.0f, 1.0f, 0.0f);
    CHECK_FALSE(physics.Raycast(up, 10.0f).hit);
}

TEST_CASE("Physics: debug lines toggle and body removal", "[physics]") {
    World world;
    auto sphere = AddBody(world, "Sphere", BodyMotionType::Dynamic, ColliderShape::Sphere,
                          glm::vec3(0.0f, 2.0f, 0.0f));
    stringra::physics::PhysicsSystem physics(world);
    physics.SyncBodiesFromWorld();

    CHECK(physics.BuildDebugLines().empty());
    physics.SetDebugDrawEnabled(true);
    CHECK(physics.BuildDebugLines().size() >= 24);

    world.DestroyEntity(sphere);
    world.ApplyPending();
    physics.SyncBodiesFromWorld();
    CHECK(physics.BodyCount() == 0);
}

TEST_CASE("Physics: repeated play/stop does not leak bodies", "[physics]") {
    for (int iteration = 0; iteration < 20; ++iteration) {
        World world;
        AddBody(world, "Ground", BodyMotionType::Static, ColliderShape::Box,
                glm::vec3(0.0f, -0.5f, 0.0f));
        AddBody(world, "Sphere", BodyMotionType::Dynamic, ColliderShape::Sphere,
                glm::vec3(0.0f, 3.0f, 0.0f));
        {
            stringra::physics::PhysicsSystem physics(world);
            physics.SyncBodiesFromWorld();
            REQUIRE(physics.BodyCount() == 2);
            physics.Step(1.0f / 60.0f);
        }
    }
}
