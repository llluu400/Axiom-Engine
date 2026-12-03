#include "stringra/math/Math.h"
#include "stringra/render/Camera.h"
#include "stringra/render/Handles.h"
#include "stringra/render/Material.h"
#include "stringra/render/Mesh.h"
#include "stringra/render/RenderTypes.h"
#include "stringra/render/SceneRenderer.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>

using namespace stringra;
using namespace stringra::render;
using Catch::Matchers::WithinAbs;

// ===============================================================
// Mesh 原语
// ===============================================================

TEST_CASE("Cube 原语顶点数/索引数固定", "[mesh]") {
    Mesh cube = primitives::MakeCube();
    REQUIRE(cube.vertices.size() == 24);  // 6 面 × 4 顶点
    REQUIRE(cube.indices.size() == 36);   // 6 面 × 2 三角形 × 3 索引
}

TEST_CASE("Cube 包围盒 [-0.5, 0.5]^3", "[mesh]") {
    Mesh cube = primitives::MakeCube();
    float minX = 1e30f, maxX = -1e30f;
    float minY = 1e30f, maxY = -1e30f;
    float minZ = 1e30f, maxZ = -1e30f;

    for (const auto& v : cube.vertices) {
        minX = std::min(minX, v.position.x); maxX = std::max(maxX, v.position.x);
        minY = std::min(minY, v.position.y); maxY = std::max(maxY, v.position.y);
        minZ = std::min(minZ, v.position.z); maxZ = std::max(maxZ, v.position.z);
    }

    REQUIRE_THAT(minX, WithinAbs(-0.5f, 1e-6f));
    REQUIRE_THAT(maxX, WithinAbs( 0.5f, 1e-6f));
    REQUIRE_THAT(minY, WithinAbs(-0.5f, 1e-6f));
    REQUIRE_THAT(maxY, WithinAbs( 0.5f, 1e-6f));
    REQUIRE_THAT(minZ, WithinAbs(-0.5f, 1e-6f));
    REQUIRE_THAT(maxZ, WithinAbs( 0.5f, 1e-6f));
}

TEST_CASE("Cube 索引有效（不越界）", "[mesh]") {
    Mesh cube = primitives::MakeCube();
    for (auto idx : cube.indices) {
        REQUIRE(idx < cube.vertices.size());
    }
    REQUIRE(cube.indices.size() % 3 == 0);
}

TEST_CASE("Sphere 顶点数/索引数按 slices/stacks 正确", "[mesh]") {
    auto sphere = primitives::MakeSphere(16, 8);
    REQUIRE(sphere.vertices.size() == (8 + 1) * (16 + 1));
    REQUIRE(sphere.indices.size() == 8 * 16 * 6);

    // 所有顶点距原点的距离 ≈ 1.0f（单位球）
    for (const auto& v : sphere.vertices) {
        float d = std::sqrt(
            v.position.x * v.position.x +
            v.position.y * v.position.y +
            v.position.z * v.position.z);
        REQUIRE_THAT(d, WithinAbs(1.0f, 1e-4f));
    }
}

TEST_CASE("Plane 所有顶点 y ≈ 0", "[mesh]") {
    auto plane = primitives::MakePlane(100.0f, 1);
    REQUIRE(plane.vertices.size() == 4);
    for (const auto& v : plane.vertices) {
        REQUIRE_THAT(v.position.y, WithinAbs(0.0f, 1e-6f));
    }

    // 所有法线朝上
    for (const auto& v : plane.vertices) {
        REQUIRE(v.normal == glm::vec3(0.0f, 1.0f, 0.0f));
    }
}

TEST_CASE("Quad 索引正确组成两个三角形", "[mesh]") {
    auto quad = primitives::MakeQuad(2.0f, 2.0f);
    REQUIRE(quad.vertices.size() == 4);
    REQUIRE(quad.indices.size() == 6);
    for (auto idx : quad.indices) {
        REQUIRE(idx < 4);
    }
}

// ===============================================================
// 顶点布局
// ===============================================================

TEST_CASE("StandardVertex 字段偏移符合 D3D11_INPUT_ELEMENT_DESC", "[layout]") {
    REQUIRE(StandardVertex::PositionOffset == 0);
    REQUIRE(StandardVertex::NormalOffset   == 3 * sizeof(float));
    REQUIRE(StandardVertex::UvOffset       == 6 * sizeof(float));
    REQUIRE(StandardVertex::SizeBytes      == 8 * sizeof(float));
}

// ===============================================================
// 相机
// ===============================================================

TEST_CASE("默认相机 Forward 朝 -Z", "[camera]") {
    Camera cam;
    auto fwd = cam.Forward();
    REQUIRE_THAT(fwd.x, WithinAbs(0.0f, 1e-5f));
    REQUIRE_THAT(fwd.y, WithinAbs(0.0f, 1e-5f));
    REQUIRE_THAT(fwd.z, WithinAbs(-1.0f, 1e-5f));
}

TEST_CASE("旋转 Yaw 90° 后 Forward 朝 -X（右手系 Rotate+Y）", "[camera]") {
    Camera cam;
    cam.yawDeg = 90.0f;  // 绕 Y 轴右手系 +90° → (0,0,-1) → (-1,0,0)
    auto fwd = cam.Forward();
    REQUIRE_THAT(fwd.x, WithinAbs(-1.0f, 1e-5f));
    REQUIRE_THAT(fwd.z, WithinAbs(0.0f, 1e-5f));
}

TEST_CASE("相机 Forward / Right / Up 相互正交且右手系", "[camera]") {
    Camera cam;
    cam.pitchDeg = 30.0f;
    cam.yawDeg   = 45.0f;

    auto fwd   = cam.Forward();
    auto right = cam.Right();
    auto up    = cam.Up();

    REQUIRE_THAT(glm::length(fwd),   WithinAbs(1.0f, 1e-6f));
    REQUIRE_THAT(glm::length(right), WithinAbs(1.0f, 1e-6f));
    REQUIRE_THAT(glm::length(up),    WithinAbs(1.0f, 1e-6f));

    REQUIRE_THAT(glm::dot(fwd, right), WithinAbs(0.0f, 1e-5f));
    REQUIRE_THAT(glm::dot(fwd, up),    WithinAbs(0.0f, 1e-5f));
    REQUIRE_THAT(glm::dot(right, up),  WithinAbs(0.0f, 1e-5f));

    // 右手系：Right × Forward ≈ Up
    auto cross = glm::cross(right, fwd);
    REQUIRE(glm::dot(cross, up) > 0.99f);
}

TEST_CASE("投影矩阵行列式不为零", "[camera]") {
    Camera cam;
    auto proj = cam.ProjectionMatrix(16.0f / 9.0f);
    float det = glm::determinant(proj);
    REQUIRE(std::isfinite(det));
    REQUIRE(std::abs(det) > 0.001f);

    // 近远裁剪点投影后 w 分量非零
    auto nearP = proj * glm::vec4(0.0f, 0.0f, cam.nearPlane, 1.0f);
    auto farP  = proj * glm::vec4(0.0f, 0.0f, cam.farPlane,  1.0f);
    REQUIRE(std::abs(nearP.w) > 0.001f);
    REQUIRE(std::abs(farP.w)  > 0.001f);
}

// ===============================================================
// 常量缓冲布局（HLSL 上传大小验证）
// ===============================================================

TEST_CASE("CB 结构体 16 字节对齐", "[cb]") {
    REQUIRE(sizeof(CBPerFrame) % 16 == 0);
    REQUIRE(sizeof(CBPerLight) % 16 == 0);
    REQUIRE(sizeof(CBPerObject) % 16 == 0);

    // CBPerObject: model (64) + normalMatrix (64) + albedo (16) + params (16) = 160
    REQUIRE(sizeof(CBPerObject) == 160);

    CBPerObject cb{};
    const auto* base = reinterpret_cast<const std::uint8_t*>(&cb);
    REQUIRE(reinterpret_cast<const std::uint8_t*>(&cb.albedo) - base == 128);
    REQUIRE(reinterpret_cast<const std::uint8_t*>(&cb.materialParams) - base == 144);
}

TEST_CASE("DrawCall 材质打包进 CBPerObject", "[cb]") {
    Material material;
    material.albedo     = glm::vec3(0.2f, 0.4f, 0.6f);
    material.metallic   = 0.3f;
    material.smoothness = 0.9f;

    DrawCall drawCall;
    drawCall.material     = &material;
    drawCall.worldMatrix  = glm::translate(glm::mat4(1.0f), glm::vec3(1.0f, 2.0f, 3.0f));
    drawCall.normalMatrix = glm::mat4(2.0f);

    const auto cb = BuildPerObjectConstants(drawCall);

    REQUIRE(cb.model == drawCall.worldMatrix);
    REQUIRE(cb.normalMatrix == drawCall.normalMatrix);
    REQUIRE_THAT(cb.albedo.r, WithinAbs(0.2f, 1e-6f));
    REQUIRE_THAT(cb.albedo.g, WithinAbs(0.4f, 1e-6f));
    REQUIRE_THAT(cb.albedo.b, WithinAbs(0.6f, 1e-6f));
    REQUIRE_THAT(cb.albedo.a, WithinAbs(0.3f, 1e-6f));
    REQUIRE_THAT(cb.materialParams.x, WithinAbs(0.9f, 1e-6f));
}

TEST_CASE("缺失材质时 CBPerObject 使用默认材质", "[cb]") {
    DrawCall drawCall;
    drawCall.worldMatrix = glm::mat4(1.0f);
    drawCall.normalMatrix = glm::mat4(1.0f);

    const auto cb = BuildPerObjectConstants(drawCall);
    const Material defaults{};

    REQUIRE_THAT(cb.albedo.r, WithinAbs(defaults.albedo.r, 1e-6f));
    REQUIRE_THAT(cb.albedo.g, WithinAbs(defaults.albedo.g, 1e-6f));
    REQUIRE_THAT(cb.albedo.b, WithinAbs(defaults.albedo.b, 1e-6f));
    REQUIRE_THAT(cb.albedo.a, WithinAbs(defaults.metallic, 1e-6f));
    REQUIRE_THAT(cb.materialParams.x, WithinAbs(defaults.smoothness, 1e-6f));
}

TEST_CASE("PixelColor 是 RGBA8 四通道", "[readback]") {
    REQUIRE(sizeof(PixelColor) == 4);
    REQUIRE(sizeof(PixelColor::value_type) == 1);
}
