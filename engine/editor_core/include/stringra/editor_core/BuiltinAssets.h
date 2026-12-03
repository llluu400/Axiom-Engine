#pragma once

#include "stringra/core/Types.h"
#include "stringra/render/Mesh.h"

#include <cstdint>
#include <string_view>
#include <vector>

namespace stringra::editor {

// 内置过程化网格目录（Cube / Sphere / Plane / Quad）。
// 固定 UUID 让场景文件可稳定引用；不依赖 Assimp（STRINGRA_ENABLE_ASSETS 关闭也可用）。
enum class BuiltinMeshKind : std::uint8_t {
    Cube = 0,
    Sphere,
    Plane,
    Quad,
};

struct BuiltinMeshInfo {
    stringra::EntityId      id = stringra::kInvalidEntityId;
    std::string_view  name;
    BuiltinMeshKind   kind = BuiltinMeshKind::Cube;
};

[[nodiscard]] const std::vector<BuiltinMeshInfo>& BuiltinMeshCatalog();
[[nodiscard]] const BuiltinMeshInfo* FindBuiltinMesh(std::string_view name);
[[nodiscard]] const BuiltinMeshInfo* FindBuiltinMeshById(stringra::EntityId id);

// 按内置 ID 生成 CPU 侧网格（未上传 GPU）。
[[nodiscard]] stringra::render::Mesh BuildBuiltinMesh(stringra::EntityId id);

// 所有内置网格共用的默认材质 ID。
[[nodiscard]] stringra::EntityId DefaultMaterialId();

} // namespace stringra::editor
