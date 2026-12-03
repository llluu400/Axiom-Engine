#pragma once

#include "stringra/math/Math.h"
#include "stringra/render/Handles.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace stringra::render {

// ---------------------------------------------------------------
// 顶点布局
// ---------------------------------------------------------------
enum class VertexAttribute : std::uint8_t {
    Position,  // float3
    Normal,    // float3
    Tangent,   // float4
    UV0,       // float2
    UV1,       // float2
    Color,     // float4
};

// MVP 用的标准顶点布局：位置 + 法线 + UV0
struct StandardVertex {
    glm::vec3 position;
    glm::vec3 normal;
    glm::vec2 uv;

    static constexpr std::size_t SizeBytes = sizeof(glm::vec3) * 2 + sizeof(glm::vec2);
    static constexpr std::size_t PositionOffset = 0;
    static constexpr std::size_t NormalOffset   = sizeof(glm::vec3);
    static constexpr std::size_t UvOffset       = sizeof(glm::vec3) * 2;
};

static_assert(sizeof(StandardVertex) == StandardVertex::SizeBytes,
              "StandardVertex must be tightly packed");

// ---------------------------------------------------------------
// Mesh：CPU 侧网格数据 + 可选 GPU 句柄（M2 里由调用方上传）
// ---------------------------------------------------------------
struct Mesh {
    std::vector<StandardVertex> vertices;
    std::vector<std::uint32_t>  indices;
    std::string                 debugName;

    // 可选：上传到 GPU 后填入的句柄（不拥有，调用方管理生命周期）
    BufferHandle vertexBuffer = kInvalidBuffer;
    BufferHandle indexBuffer  = kInvalidBuffer;
};

// ---------------------------------------------------------------
// 原语生成器：直接生成顶点/索引，不做优化。
// ---------------------------------------------------------------
namespace primitives {

// 单位立方体（[-0.5, 0.5]^3），24 顶点（每面 4 顶点共享法线）
[[nodiscard]] Mesh MakeCube();

// 单位球（半径 1），slices = 经度分段，stacks = 纬度分段
[[nodiscard]] Mesh MakeSphere(std::uint32_t slices = 32, std::uint32_t stacks = 16);

// 平面（XZ 平面，边长 size，分段 subdivisions）
[[nodiscard]] Mesh MakePlane(float size = 100.0f, std::uint32_t subdivisions = 1);

// 中心矩形（XY 平面，尺寸 width x height）
[[nodiscard]] Mesh MakeQuad(float width = 1.0f, float height = 1.0f);

} // namespace primitives
} // namespace stringra::render
