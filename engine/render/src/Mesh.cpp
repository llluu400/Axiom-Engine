#include "stringra/render/Mesh.h"

#include <cmath>
#include <cstddef>

namespace stringra::render {

// ---------------------------------------------------------------
// primitives::MakeCube
// 单位立方体 [-0.5, 0.5]^3，每面 4 顶点，2 三角形，共用面法线。
// 24 顶点 / 36 索引。
// ---------------------------------------------------------------
Mesh primitives::MakeCube() {
    Mesh mesh;
    mesh.debugName = "Cube";

    // 面定义：中心位置 + 法线
    struct FaceData {
        glm::vec3 center;
        glm::vec3 normal;
        // 右下角相对于 center 的两个轴（按右手法则）
        glm::vec3 u, v;
    };

    const FaceData faces[6] = {
        // +X 面
        { glm::vec3( 0.5f,  0.0f,  0.0f), glm::vec3( 1.0f,  0.0f,  0.0f),
          glm::vec3( 0.0f,  0.0f, -1.0f), glm::vec3( 0.0f,  1.0f,  0.0f) },
        // -X 面
        { glm::vec3(-0.5f,  0.0f,  0.0f), glm::vec3(-1.0f,  0.0f,  0.0f),
          glm::vec3( 0.0f,  0.0f,  1.0f), glm::vec3( 0.0f,  1.0f,  0.0f) },
        // +Y 面
        { glm::vec3( 0.0f,  0.5f,  0.0f), glm::vec3( 0.0f,  1.0f,  0.0f),
          glm::vec3( 1.0f,  0.0f,  0.0f), glm::vec3( 0.0f,  0.0f, -1.0f) },
        // -Y 面
        { glm::vec3( 0.0f, -0.5f,  0.0f), glm::vec3( 0.0f, -1.0f,  0.0f),
          glm::vec3( 1.0f,  0.0f,  0.0f), glm::vec3( 0.0f,  0.0f,  1.0f) },
        // +Z 面
        { glm::vec3( 0.0f,  0.0f,  0.5f), glm::vec3( 0.0f,  0.0f,  1.0f),
          glm::vec3( 1.0f,  0.0f,  0.0f), glm::vec3( 0.0f,  1.0f,  0.0f) },
        // -Z 面
        { glm::vec3( 0.0f,  0.0f, -0.5f), glm::vec3( 0.0f,  0.0f, -1.0f),
          glm::vec3(-1.0f,  0.0f,  0.0f), glm::vec3( 0.0f,  1.0f,  0.0f) },
    };

    mesh.vertices.reserve(24);
    mesh.indices.reserve(36);

    for (const auto& face : faces) {
        const std::size_t base = mesh.vertices.size();

        // 四个角：face.center ± 0.5 * u ± 0.5 * v
        auto makeCorner = [&](float su, float sv) -> StandardVertex {
            StandardVertex vtx;
            vtx.position = face.center + su * 0.5f * face.u + sv * 0.5f * face.v;
            vtx.normal   = face.normal;
            vtx.uv       = glm::vec2(su * 0.5f + 0.5f, sv * 0.5f + 0.5f);
            return vtx;
        };

        // uv 布局：(0,0) = 左下, (1,0) = 右下, (0,1) = 左上, (1,1) = 右上
        mesh.vertices.push_back(makeCorner(-1.0f, -1.0f)); // 0: 左下
        mesh.vertices.push_back(makeCorner( 1.0f, -1.0f)); // 1: 右下
        mesh.vertices.push_back(makeCorner(-1.0f,  1.0f)); // 2: 左上
        mesh.vertices.push_back(makeCorner( 1.0f,  1.0f)); // 3: 右上

        // 两个三角形：0-1-2 + 1-3-2（右手系）
        mesh.indices.push_back(static_cast<std::uint32_t>(base + 0));
        mesh.indices.push_back(static_cast<std::uint32_t>(base + 1));
        mesh.indices.push_back(static_cast<std::uint32_t>(base + 2));
        mesh.indices.push_back(static_cast<std::uint32_t>(base + 1));
        mesh.indices.push_back(static_cast<std::uint32_t>(base + 3));
        mesh.indices.push_back(static_cast<std::uint32_t>(base + 2));
    }

    return mesh;
}

// ---------------------------------------------------------------
// primitives::MakeSphere
// UV sphere：slices 经度（绕 Y），stacks 纬度（从 +Y 到 -Y）
// ---------------------------------------------------------------
Mesh primitives::MakeSphere(std::uint32_t slices, std::uint32_t stacks) {
    Mesh mesh;
    mesh.debugName = "Sphere";

    slices = std::max<std::uint32_t>(3, slices);
    stacks = std::max<std::uint32_t>(2, stacks);

    mesh.vertices.reserve((stacks + 1) * (slices + 1));
    mesh.indices.reserve(stacks * slices * 6);

    for (std::uint32_t stack = 0; stack <= stacks; ++stack) {
        const float phi   = stringra::kPi * static_cast<float>(stack) / static_cast<float>(stacks);
        const float sinPhi = std::sin(phi);
        const float cosPhi = std::cos(phi);

        for (std::uint32_t slice = 0; slice <= slices; ++slice) {
            const float theta = 2.0f * stringra::kPi * static_cast<float>(slice) / static_cast<float>(slices);
            const float sinTheta = std::sin(theta);
            const float cosTheta = std::cos(theta);

            StandardVertex v;
            v.position = glm::vec3(
                sinPhi * cosTheta,
                cosPhi,
                sinPhi * sinTheta);
            v.normal   = v.position;  // 单位球上法线 = 位置
            v.uv       = glm::vec2(
                static_cast<float>(slice) / static_cast<float>(slices),
                static_cast<float>(stack) / static_cast<float>(stacks));
            mesh.vertices.push_back(v);
        }
    }

    const auto vertexIndex = [slices](std::uint32_t stack, std::uint32_t slice) -> std::uint32_t {
        return stack * (slices + 1) + slice;
    };

    for (std::uint32_t stack = 0; stack < stacks; ++stack) {
        for (std::uint32_t slice = 0; slice < slices; ++slice) {
            const std::uint32_t a = vertexIndex(stack,     slice);
            const std::uint32_t b = vertexIndex(stack + 1, slice);
            const std::uint32_t c = vertexIndex(stack,     slice + 1);
            const std::uint32_t d = vertexIndex(stack + 1, slice + 1);

            mesh.indices.push_back(a);
            mesh.indices.push_back(b);
            mesh.indices.push_back(c);

            mesh.indices.push_back(b);
            mesh.indices.push_back(d);
            mesh.indices.push_back(c);
        }
    }

    return mesh;
}

// ---------------------------------------------------------------
// primitives::MakePlane
// XZ 平面，y = 0，顶点法线 +Y。subdivisions × subdivisions 分段。
// ---------------------------------------------------------------
Mesh primitives::MakePlane(float size, std::uint32_t subdivisions) {
    Mesh mesh;
    mesh.debugName = "Plane";

    subdivisions = std::max<std::uint32_t>(1, subdivisions);

    const float halfSize = size * 0.5f;
    const float step     = size / static_cast<float>(subdivisions);
    const float uvStep   = 1.0f / static_cast<float>(subdivisions);

    mesh.vertices.reserve((subdivisions + 1) * (subdivisions + 1));
    mesh.indices.reserve(subdivisions * subdivisions * 6);

    for (std::uint32_t j = 0; j <= subdivisions; ++j) {
        for (std::uint32_t i = 0; i <= subdivisions; ++i) {
            StandardVertex v;
            v.position = glm::vec3(
                -halfSize + static_cast<float>(i) * step,
                0.0f,
                -halfSize + static_cast<float>(j) * step);
            v.normal = glm::vec3(0.0f, 1.0f, 0.0f);
            v.uv     = glm::vec2(
                static_cast<float>(i) * uvStep,
                static_cast<float>(j) * uvStep);
            mesh.vertices.push_back(v);
        }
    }

    const auto idx = [subdivisions](std::uint32_t i, std::uint32_t j) -> std::uint32_t {
        return j * (subdivisions + 1) + i;
    };

    for (std::uint32_t j = 0; j < subdivisions; ++j) {
        for (std::uint32_t i = 0; i < subdivisions; ++i) {
            const std::uint32_t a = idx(i,     j);
            const std::uint32_t b = idx(i + 1, j);
            const std::uint32_t c = idx(i,     j + 1);
            const std::uint32_t d = idx(i + 1, j + 1);

            // 面朝下时顶点顺序应使法线朝 -Y（背面剔除）
            // 但我们从 +Y 往下看，顺时针才是背面，所以用逆时针
            mesh.indices.push_back(a);
            mesh.indices.push_back(c);
            mesh.indices.push_back(b);

            mesh.indices.push_back(b);
            mesh.indices.push_back(c);
            mesh.indices.push_back(d);
        }
    }

    return mesh;
}

// ---------------------------------------------------------------
// primitives::MakeQuad
// XY 平面矩形，法线 +Z
// ---------------------------------------------------------------
Mesh primitives::MakeQuad(float width, float height) {
    Mesh mesh;
    mesh.debugName = "Quad";

    const float hw = width * 0.5f;
    const float hh = height * 0.5f;

    mesh.vertices = {
        { glm::vec3(-hw, -hh, 0.0f), glm::vec3(0.0f, 0.0f, 1.0f), glm::vec2(0.0f, 0.0f) },
        { glm::vec3( hw, -hh, 0.0f), glm::vec3(0.0f, 0.0f, 1.0f), glm::vec2(1.0f, 0.0f) },
        { glm::vec3(-hw,  hh, 0.0f), glm::vec3(0.0f, 0.0f, 1.0f), glm::vec2(0.0f, 1.0f) },
        { glm::vec3( hw,  hh, 0.0f), glm::vec3(0.0f, 0.0f, 1.0f), glm::vec2(1.0f, 1.0f) },
    };

    mesh.indices = { 0, 2, 1, 1, 2, 3 };

    return mesh;
}

} // namespace stringra::render
