#include "stringra/editor_core/BuiltinAssets.h"

#include "stringra/render/Mesh.h"

namespace stringra::editor {

namespace {

// 固定 UUID：含义是 "内置网格"，高位标记 0xB1 便于人工识别。
constexpr stringra::EntityId kCubeId   = 0xB100000000000001ull;
constexpr stringra::EntityId kSphereId = 0xB100000000000002ull;
constexpr stringra::EntityId kPlaneId  = 0xB100000000000003ull;
constexpr stringra::EntityId kQuadId   = 0xB100000000000004ull;
constexpr stringra::EntityId kDefaultMaterialId = 0xB1A0000000000001ull;

std::vector<BuiltinMeshInfo> BuildCatalog() {
    return {
        {kCubeId,   "Cube",   BuiltinMeshKind::Cube},
        {kSphereId, "Sphere", BuiltinMeshKind::Sphere},
        {kPlaneId,  "Plane",  BuiltinMeshKind::Plane},
        {kQuadId,   "Quad",   BuiltinMeshKind::Quad},
    };
}

} // namespace

const std::vector<BuiltinMeshInfo>& BuiltinMeshCatalog() {
    static const std::vector<BuiltinMeshInfo> catalog = BuildCatalog();
    return catalog;
}

const BuiltinMeshInfo* FindBuiltinMesh(std::string_view name) {
    for (const auto& info : BuiltinMeshCatalog()) {
        if (info.name == name) return &info;
    }
    return nullptr;
}

const BuiltinMeshInfo* FindBuiltinMeshById(stringra::EntityId id) {
    if (id == stringra::kInvalidEntityId) return nullptr;
    for (const auto& info : BuiltinMeshCatalog()) {
        if (info.id == id) return &info;
    }
    return nullptr;
}

stringra::render::Mesh BuildBuiltinMesh(stringra::EntityId id) {
    const BuiltinMeshInfo* info = FindBuiltinMeshById(id);
    if (info == nullptr) return {};

    stringra::render::Mesh mesh;
    switch (info->kind) {
        case BuiltinMeshKind::Cube:
            mesh = stringra::render::primitives::MakeCube();
            break;
        case BuiltinMeshKind::Sphere:
            mesh = stringra::render::primitives::MakeSphere(32, 16);
            break;
        case BuiltinMeshKind::Plane:
            mesh = stringra::render::primitives::MakePlane(40.0f, 1);
            break;
        case BuiltinMeshKind::Quad:
            mesh = stringra::render::primitives::MakeQuad(1.0f, 1.0f);
            break;
    }
    mesh.debugName = std::string(info->name);
    return mesh;
}

stringra::EntityId DefaultMaterialId() { return kDefaultMaterialId; }

} // namespace stringra::editor
