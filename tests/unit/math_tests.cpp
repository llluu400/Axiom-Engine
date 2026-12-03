#include "stringra/math/Aabb.h"
#include "stringra/math/Frustum.h"
#include "stringra/math/Math.h"
#include "stringra/math/Ray.h"
#include "stringra/math/Transform.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>

using Catch::Matchers::WithinAbs;

namespace {

void CheckEulerRoundTrip(const glm::vec3& degrees) {
    const glm::quat rotation = stringra::QuatFromEulerDegrees(degrees);
    const glm::vec3 back = stringra::EulerDegreesFromQuat(rotation);

    REQUIRE_THAT(back.x, WithinAbs(degrees.x, 0.02));
    REQUIRE_THAT(back.y, WithinAbs(degrees.y, 0.02));
    REQUIRE_THAT(back.z, WithinAbs(degrees.z, 0.02));
}

} // namespace

TEST_CASE("Transform 局部矩阵为 T*R*S", "[math][transform]") {
    stringra::Transform transform;
    transform.position = glm::vec3(1.0f, 2.0f, 3.0f);
    transform.scale = glm::vec3(2.0f, 3.0f, 4.0f);

    const glm::mat4 matrix = transform.ToMatrix();

    REQUIRE_THAT(matrix[3][0], WithinAbs(1.0, 1e-6));
    REQUIRE_THAT(matrix[3][1], WithinAbs(2.0, 1e-6));
    REQUIRE_THAT(matrix[3][2], WithinAbs(3.0, 1e-6));
    REQUIRE_THAT(matrix[0][0], WithinAbs(2.0, 1e-6));
    REQUIRE_THAT(matrix[1][1], WithinAbs(3.0, 1e-6));
    REQUIRE_THAT(matrix[2][2], WithinAbs(4.0, 1e-6));
}

TEST_CASE("父世界矩阵与局部矩阵相乘", "[math][transform]") {
    stringra::Transform parent;
    parent.position = glm::vec3(5.0f, 0.0f, 0.0f);

    stringra::Transform child;
    child.position = glm::vec3(0.0f, 1.0f, 0.0f);

    const glm::mat4 world = stringra::ComposeWorldMatrix(parent.ToMatrix(), child);
    const glm::vec3 worldPosition = glm::vec3(world[3]);

    REQUIRE_THAT(worldPosition.x, WithinAbs(5.0, 1e-5));
    REQUIRE_THAT(worldPosition.y, WithinAbs(1.0, 1e-5));
    REQUIRE_THAT(worldPosition.z, WithinAbs(0.0, 1e-5));
}

TEST_CASE("欧拉角与四元数往返一致", "[math][transform]") {
    CheckEulerRoundTrip(glm::vec3(30.0f, 45.0f, 20.0f));
    CheckEulerRoundTrip(glm::vec3(-15.0f, 60.0f, -35.0f));
    CheckEulerRoundTrip(glm::vec3(70.0f, -40.0f, 10.0f));
    CheckEulerRoundTrip(glm::vec3(0.0f, 0.0f, 90.0f));
}

TEST_CASE("万向节锁附近不产生 NaN", "[math][transform]") {
    const glm::quat rotation = stringra::QuatFromEulerDegrees(glm::vec3(10.0f, 90.0f, 20.0f));
    const glm::vec3 euler = stringra::EulerDegreesFromQuat(rotation);

    REQUIRE(std::isfinite(euler.x));
    REQUIRE(std::isfinite(euler.y));
    REQUIRE(std::isfinite(euler.z));
    REQUIRE_THAT(euler.y, WithinAbs(90.0, 1e-3));
}

TEST_CASE("矩阵分解还原位置/缩放/旋转", "[math][transform]") {
    stringra::Transform original;
    original.position = glm::vec3(1.0f, -2.0f, 3.0f);
    original.rotation = stringra::QuatFromEulerDegrees(glm::vec3(20.0f, 35.0f, -10.0f));
    original.scale = glm::vec3(2.0f, 3.0f, 4.0f);

    stringra::Transform decomposed;
    decomposed.SetFromMatrix(original.ToMatrix());

    REQUIRE_THAT(decomposed.position.x, WithinAbs(1.0, 1e-5));
    REQUIRE_THAT(decomposed.position.y, WithinAbs(-2.0, 1e-5));
    REQUIRE_THAT(decomposed.position.z, WithinAbs(3.0, 1e-5));

    REQUIRE_THAT(decomposed.scale.x, WithinAbs(2.0, 1e-5));
    REQUIRE_THAT(decomposed.scale.y, WithinAbs(3.0, 1e-5));
    REQUIRE_THAT(decomposed.scale.z, WithinAbs(4.0, 1e-5));

    REQUIRE_THAT(std::abs(glm::dot(original.rotation, decomposed.rotation)), WithinAbs(1.0, 1e-5));
}

TEST_CASE("AABB 变换后重新包围", "[math][aabb]") {
    const stringra::Aabb aabb{glm::vec3(-1.0f), glm::vec3(1.0f)};
    const glm::mat4 translation = glm::translate(glm::mat4(1.0f), glm::vec3(10.0f, 0.0f, 0.0f));
    const stringra::Aabb transformed = aabb.Transformed(translation);

    REQUIRE_THAT(transformed.minCorner.x, WithinAbs(9.0, 1e-5));
    REQUIRE_THAT(transformed.maxCorner.x, WithinAbs(11.0, 1e-5));
    REQUIRE(transformed.Contains(glm::vec3(10.0f, 0.0f, 0.0f)));
    REQUIRE_FALSE(transformed.Contains(glm::vec3(8.0f, 0.0f, 0.0f)));
}

TEST_CASE("射线与 AABB 求交", "[math][ray]") {
    const stringra::Aabb aabb = stringra::Aabb::FromCenterExtents(glm::vec3(0.0f), glm::vec3(1.0f));

    stringra::Ray ray;
    ray.origin = glm::vec3(0.0f, 0.0f, 5.0f);
    ray.direction = glm::vec3(0.0f, 0.0f, -1.0f);

    float distance = 0.0f;
    REQUIRE(stringra::IntersectRayAabb(ray, aabb, 100.0f, &distance));
    REQUIRE_THAT(distance, WithinAbs(4.0, 1e-5));

    stringra::Ray upward = ray;
    upward.direction = glm::vec3(0.0f, 0.0f, 1.0f);
    REQUIRE_FALSE(stringra::IntersectRayAabb(upward, aabb, 100.0f, nullptr));

    // 超过最大距离应视为未命中。
    REQUIRE_FALSE(stringra::IntersectRayAabb(ray, aabb, 3.0f, nullptr));
}

TEST_CASE("射线与旋转 OBB 求交", "[math][ray]") {
    stringra::Obb obb;
    obb.center = glm::vec3(0.0f);
    obb.halfExtents = glm::vec3(2.0f, 1.0f, 0.5f);
    obb.rotation = glm::angleAxis(stringra::ToRadians(45.0f), glm::vec3(0.0f, 1.0f, 0.0f));

    stringra::Ray ray;
    ray.origin = glm::vec3(0.0f, 0.0f, 5.0f);
    ray.direction = glm::vec3(0.0f, 0.0f, -1.0f);
    REQUIRE(stringra::IntersectRayObb(ray, obb, 100.0f, nullptr));

    stringra::Ray miss = ray;
    miss.origin = glm::vec3(3.5f, 0.0f, 5.0f);
    REQUIRE_FALSE(stringra::IntersectRayObb(miss, obb, 100.0f, nullptr));
}

TEST_CASE("透视视锥剔除前后左右", "[math][frustum]") {
    const glm::mat4 view = glm::lookAt(glm::vec3(0.0f), glm::vec3(0.0f, 0.0f, -1.0f),
                                       glm::vec3(0.0f, 1.0f, 0.0f));
    const glm::mat4 projection =
        glm::perspective(stringra::ToRadians(60.0f), 1.0f, 0.1f, 100.0f);
    const stringra::Frustum frustum = stringra::Frustum::FromViewProjection(projection * view);

    const stringra::Aabb visible = stringra::Aabb::FromCenterExtents(glm::vec3(0.0f, 0.0f, -5.0f),
                                                         glm::vec3(0.5f));
    REQUIRE(frustum.TestAabb(visible));

    const stringra::Aabb behindCamera = stringra::Aabb::FromCenterExtents(glm::vec3(0.0f, 0.0f, 5.0f),
                                                              glm::vec3(0.5f));
    REQUIRE_FALSE(frustum.TestAabb(behindCamera));

    const stringra::Aabb farRight = stringra::Aabb::FromCenterExtents(glm::vec3(50.0f, 0.0f, -5.0f),
                                                          glm::vec3(0.5f));
    REQUIRE_FALSE(frustum.TestAabb(farRight));

    const stringra::Aabb beyondFarPlane = stringra::Aabb::FromCenterExtents(glm::vec3(0.0f, 0.0f, -150.0f),
                                                                glm::vec3(0.5f));
    REQUIRE_FALSE(frustum.TestAabb(beyondFarPlane));
}
