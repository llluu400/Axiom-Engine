#include "ax/editor_core/BuiltinAssets.h"

#include "ax/render/Mesh.h"

namespace ax::editor {

namespace {

// 固定 UUID：含义是 "内置网格"，高位标记 0xB1 便于人工识别。
constexpr ax::EntityId kCubeId   = 0xB100000000000001ull;
constexpr ax::EntityId kSphereId = 0xB100000000000002ull;
constexpr ax::EntityId kPlaneId  = 0xB100000000000003ull;
constexpr ax::EntityId kQuadId   = 0xB100000000000004ull;
constexpr ax::EntityId kDefaultMaterialId = 0xB1A0000000000001ull;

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

const BuiltinMeshInfo* FindBuiltinMeshById(ax::EntityId id) {
    if (id == ax::kInvalidEntityId) return nullptr;
    for (const auto& info : BuiltinMeshCatalog()) {
        if (info.id == id) return &info;
    }
    return nullptr;
}

ax::render::Mesh BuildBuiltinMesh(ax::EntityId id) {
    const BuiltinMeshInfo* info = FindBuiltinMeshById(id);
    if (info == nullptr) return {};

    ax::render::Mesh mesh;
    switch (info->kind) {
        case BuiltinMeshKind::Cube:
            mesh = ax::render::primitives::MakeCube();
            break;
        case BuiltinMeshKind::Sphere:
            mesh = ax::render::primitives::MakeSphere(32, 16);
            break;
        case BuiltinMeshKind::Plane:
            mesh = ax::render::primitives::MakePlane(40.0f, 1);
            break;
        case BuiltinMeshKind::Quad:
            mesh = ax::render::primitives::MakeQuad(1.0f, 1.0f);
            break;
    }
    mesh.debugName = std::string(info->name);
    return mesh;
}

ax::EntityId DefaultMaterialId() { return kDefaultMaterialId; }

} // namespace ax::editor
