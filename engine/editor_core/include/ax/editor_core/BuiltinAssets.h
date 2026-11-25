#pragma once

#include "ax/core/Types.h"
#include "ax/render/Mesh.h"

#include <cstdint>
#include <string_view>
#include <vector>

namespace ax::editor {

// 内置过程化网格目录（Cube / Sphere / Plane / Quad）。
// 固定 UUID 让场景文件可稳定引用；不依赖 Assimp（AX_ENABLE_ASSETS 关闭也可用）。
enum class BuiltinMeshKind : std::uint8_t {
    Cube = 0,
    Sphere,
    Plane,
    Quad,
};

struct BuiltinMeshInfo {
    ax::EntityId      id = ax::kInvalidEntityId;
    std::string_view  name;
    BuiltinMeshKind   kind = BuiltinMeshKind::Cube;
};

[[nodiscard]] const std::vector<BuiltinMeshInfo>& BuiltinMeshCatalog();
[[nodiscard]] const BuiltinMeshInfo* FindBuiltinMesh(std::string_view name);
[[nodiscard]] const BuiltinMeshInfo* FindBuiltinMeshById(ax::EntityId id);

// 按内置 ID 生成 CPU 侧网格（未上传 GPU）。
[[nodiscard]] ax::render::Mesh BuildBuiltinMesh(ax::EntityId id);

// 所有内置网格共用的默认材质 ID。
[[nodiscard]] ax::EntityId DefaultMaterialId();

} // namespace ax::editor
