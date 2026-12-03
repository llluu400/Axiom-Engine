#include "stringra/scene/Serialization.h"
#include "stringra/core/Log.h"
#include "stringra/core/Uuid.h"

#include "stringra/scene/components/Hierarchy.h"
#include "stringra/scene/components/TransformComponent.h"
#include "stringra/scene/components/MeshRendererComponent.h"
#include "stringra/scene/components/LightComponents.h"
#include "stringra/scene/components/CameraComponent.h"
#include "stringra/scene/components/AudioSourceComponent.h"
#include "stringra/scene/components/PhysicsComponents.h"
#include "stringra/scene/components/LogicModuleComponent.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <unordered_set>

namespace stringra::scene {

using json = nlohmann::json;

namespace {

// ---------------------------------------------------------------------------
// 组件 writer：const World& + entt::entity → json（optional）
// ---------------------------------------------------------------------------
using WriteFn = std::function<std::optional<json>(const World&, entt::entity)>;

static const std::unordered_map<std::string, WriteFn> kWriters = {
    // Transform
    {"stringra::scene::TransformComponent", [](const World& w, entt::entity h) -> std::optional<json> {
        if (auto* c = w.Registry().try_get<TransformComponent>(h)) {
            json j;
            j["position"]  = {c->position.x, c->position.y, c->position.z};
            j["rotation"]   = {c->rotation.w, c->rotation.x, c->rotation.y, c->rotation.z};
            j["scale"]      = {c->scale.x, c->scale.y, c->scale.z};
            return j;
        }
        return std::nullopt;
    }},
    // MeshRenderer
    {"stringra::scene::MeshRendererComponent", [](const World& w, entt::entity h) -> std::optional<json> {
        if (auto* c = w.Registry().try_get<MeshRendererComponent>(h)) {
            json j;
            if (c->meshUuid != 0)     j["mesh"]     = stringra::ToHexId(c->meshUuid);
            if (c->materialUuid != 0) j["material"] = stringra::ToHexId(c->materialUuid);
            return j;
        }
        return std::nullopt;
    }},
    // DirectionalLight
    {"stringra::scene::DirectionalLightComponent", [](const World& w, entt::entity h) -> std::optional<json> {
        if (auto* c = w.Registry().try_get<DirectionalLightComponent>(h)) {
            json j;
            j["direction"] = {c->direction.x, c->direction.y, c->direction.z};
            j["color"]     = {c->color.x, c->color.y, c->color.z};
            j["intensity"] = c->intensity;
            return j;
        }
        return std::nullopt;
    }},
    // PointLight
    {"stringra::scene::PointLightComponent", [](const World& w, entt::entity h) -> std::optional<json> {
        if (auto* c = w.Registry().try_get<PointLightComponent>(h)) {
            json j;
            j["color"]     = {c->color.x, c->color.y, c->color.z};
            j["intensity"] = c->intensity;
            j["range"]     = c->range;
            return j;
        }
        return std::nullopt;
    }},
    // Camera
    {"stringra::scene::CameraComponent", [](const World& w, entt::entity h) -> std::optional<json> {
        if (auto* c = w.Registry().try_get<CameraComponent>(h)) {
            json j;
            j["orthographic"] = c->orthographic;
            j["fovYDeg"]      = c->fovYDeg;
            j["orthoSize"]    = c->orthoSize;
            j["nearPlane"]    = c->nearPlane;
            j["farPlane"]     = c->farPlane;
            return j;
        }
        return std::nullopt;
    }},
    // AudioSource
    {"stringra::scene::AudioSourceComponent", [](const World& w, entt::entity h) -> std::optional<json> {
        if (auto* c = w.Registry().try_get<AudioSourceComponent>(h)) {
            json j;
            if (c->clip != 0) j["clip"] = stringra::ToHexId(c->clip);
            j["playOnStart"] = c->playOnStart;
            j["loop"]        = c->loop;
            j["volume"]      = c->volume;
            j["pitch"]       = c->pitch;
            j["spatialized"] = c->spatialized;
            j["minDistance"] = c->minDistance;
            j["maxDistance"] = c->maxDistance;
            return j;
        }
        return std::nullopt;
    }},
    // AudioListener（空组件，存在即写出空对象）
    {"stringra::scene::AudioListenerComponent", [](const World& w, entt::entity h) -> std::optional<json> {
        if (auto* c = w.Registry().try_get<AudioListenerComponent>(h)) {
            json j;
            j["enabled"] = c->enabled;
            return j;
        }
        return std::nullopt;
    }},
    // RigidBody
    {"stringra::scene::RigidBodyComponent", [](const World& w, entt::entity h) -> std::optional<json> {
        if (auto* c = w.Registry().try_get<RigidBodyComponent>(h)) {
            json j;
            j["motion"]      = static_cast<std::uint8_t>(c->motion);
            j["mass"]        = c->mass;
            j["friction"]    = c->friction;
            j["restitution"] = c->restitution;
            j["useGravity"]  = c->useGravity;
            return j;
        }
        return std::nullopt;
    }},
    // Collider
    {"stringra::scene::ColliderComponent", [](const World& w, entt::entity h) -> std::optional<json> {
        if (auto* c = w.Registry().try_get<ColliderComponent>(h)) {
            json j;
            j["shape"]       = static_cast<std::uint8_t>(c->shape);
            j["halfExtents"] = {c->halfExtents.x, c->halfExtents.y, c->halfExtents.z};
            j["radius"]      = c->radius;
            j["height"]      = c->height;
            j["offset"]      = {c->offset.x, c->offset.y, c->offset.z};
            j["isTrigger"]   = c->isTrigger;
            return j;
        }
        return std::nullopt;
    }},
    // LogicModule
    {"stringra::scene::LogicModuleComponent", [](const World& w, entt::entity h) -> std::optional<json> {
        if (auto* c = w.Registry().try_get<LogicModuleComponent>(h)) {
            json j;
            j["moduleName"]     = c->moduleName;
            j["propertiesJson"] = c->propertiesJson;
            j["enabled"]        = c->enabled;
            return j;
        }
        return std::nullopt;
    }},
};

// 仅用于输出：固定顺序，保证 JSON 逐字节可重现（AC-13/AC-16）。
static const std::vector<std::string> kWriterKeys = {
    "stringra::scene::TransformComponent",
    "stringra::scene::MeshRendererComponent",
    "stringra::scene::DirectionalLightComponent",
    "stringra::scene::PointLightComponent",
    "stringra::scene::CameraComponent",
    "stringra::scene::AudioSourceComponent",
    "stringra::scene::AudioListenerComponent",
    "stringra::scene::RigidBodyComponent",
    "stringra::scene::ColliderComponent",
    "stringra::scene::LogicModuleComponent",
};

// ---------------------------------------------------------------------------
// 组件 reader：json + World& + entt::entity → void（emplace 组件）
// ---------------------------------------------------------------------------
using ReadFn = std::function<void(const json&, World&, entt::entity)>;

static const std::unordered_map<std::string, ReadFn> kReaders = {
    {"stringra::scene::TransformComponent", [](const json& j, World& w, entt::entity h) {
        TransformComponent c;
        auto& p = j["position"];
        c.position  = glm::vec3(p[0].get<float>(), p[1].get<float>(), p[2].get<float>());
        auto& r = j["rotation"];
        c.rotation  = glm::quat(r[0].get<float>(), r[1].get<float>(), r[2].get<float>(), r[3].get<float>());
        auto& s = j["scale"];
        c.scale     = glm::vec3(s[0].get<float>(), s[1].get<float>(), s[2].get<float>());
        w.Registry().emplace_or_replace<TransformComponent>(h, c);
    }},
    {"stringra::scene::MeshRendererComponent", [](const json& j, World& w, entt::entity h) {
        MeshRendererComponent c;
        if (j.contains("mesh") && !j["mesh"].is_null()) {
            auto r = stringra::ParseHexId(j["mesh"].get<std::string>());
            if (r.ok()) c.meshUuid = r.value();
        }
        if (j.contains("material") && !j["material"].is_null()) {
            auto r = stringra::ParseHexId(j["material"].get<std::string>());
            if (r.ok()) c.materialUuid = r.value();
        }
        w.Registry().emplace_or_replace<MeshRendererComponent>(h, c);
    }},
    {"stringra::scene::DirectionalLightComponent", [](const json& j, World& w, entt::entity h) {
        DirectionalLightComponent c;
        auto& d = j["direction"];
        c.direction = glm::vec3(d[0].get<float>(), d[1].get<float>(), d[2].get<float>());
        auto& col = j["color"];
        c.color     = glm::vec3(col[0].get<float>(), col[1].get<float>(), col[2].get<float>());
        c.intensity = j.value("intensity", 1.0f);
        w.Registry().emplace_or_replace<DirectionalLightComponent>(h, c);
    }},
    {"stringra::scene::PointLightComponent", [](const json& j, World& w, entt::entity h) {
        PointLightComponent c;
        auto& col = j["color"];
        c.color     = glm::vec3(col[0].get<float>(), col[1].get<float>(), col[2].get<float>());
        c.intensity = j.value("intensity", 1.0f);
        c.range     = j.value("range", 20.0f);
        w.Registry().emplace_or_replace<PointLightComponent>(h, c);
    }},
    {"stringra::scene::CameraComponent", [](const json& j, World& w, entt::entity h) {
        CameraComponent c;
        c.orthographic = j.value("orthographic", false);
        c.fovYDeg      = j.value("fovYDeg", 45.0f);
        c.orthoSize    = j.value("orthoSize", 10.0f);
        c.nearPlane    = j.value("nearPlane", 0.1f);
        c.farPlane     = j.value("farPlane", 1000.0f);
        w.Registry().emplace_or_replace<CameraComponent>(h, c);
    }},
    {"stringra::scene::AudioSourceComponent", [](const json& j, World& w, entt::entity h) {
        AudioSourceComponent c;
        if (j.contains("clip") && j["clip"].is_string()) {
            auto r = stringra::ParseHexId(j["clip"].get<std::string>());
            if (r.ok()) c.clip = r.value();
        }
        c.playOnStart = j.value("playOnStart", false);
        c.loop        = j.value("loop", false);
        c.volume      = j.value("volume", 1.0f);
        c.pitch       = j.value("pitch", 1.0f);
        c.spatialized = j.value("spatialized", false);
        c.minDistance = j.value("minDistance", 1.0f);
        c.maxDistance = j.value("maxDistance", 20.0f);
        w.Registry().emplace_or_replace<AudioSourceComponent>(h, c);
    }},
    {"stringra::scene::AudioListenerComponent", [](const json& j, World& w, entt::entity h) {
        AudioListenerComponent c;
        c.enabled = j.value("enabled", true);
        w.Registry().emplace_or_replace<AudioListenerComponent>(h, c);
    }},
    {"stringra::scene::RigidBodyComponent", [](const json& j, World& w, entt::entity h) {
        RigidBodyComponent c;
        const int motion = j.value("motion", 0);
        if (motion >= 0 && motion <= 2) c.motion = static_cast<BodyMotionType>(motion);
        c.mass        = j.value("mass", 1.0f);
        c.friction    = j.value("friction", 0.5f);
        c.restitution = j.value("restitution", 0.0f);
        c.useGravity  = j.value("useGravity", true);
        w.Registry().emplace_or_replace<RigidBodyComponent>(h, c);
    }},
    {"stringra::scene::ColliderComponent", [](const json& j, World& w, entt::entity h) {
        ColliderComponent c;
        const int shape = j.value("shape", 0);
        if (shape >= 0 && shape <= 2) c.shape = static_cast<ColliderShape>(shape);
        if (j.contains("halfExtents") && j["halfExtents"].is_array()) {
            auto& v = j["halfExtents"];
            c.halfExtents = glm::vec3(v[0].get<float>(), v[1].get<float>(), v[2].get<float>());
        }
        c.radius    = j.value("radius", 0.5f);
        c.height    = j.value("height", 1.0f);
        if (j.contains("offset") && j["offset"].is_array()) {
            auto& v = j["offset"];
            c.offset = glm::vec3(v[0].get<float>(), v[1].get<float>(), v[2].get<float>());
        }
        c.isTrigger = j.value("isTrigger", false);
        w.Registry().emplace_or_replace<ColliderComponent>(h, c);
    }},
    {"stringra::scene::LogicModuleComponent", [](const json& j, World& w, entt::entity h) {
        LogicModuleComponent c;
        c.moduleName     = j.value("moduleName", std::string("sample_game_module"));
        c.propertiesJson = j.value("propertiesJson", std::string("{}"));
        c.enabled        = j.value("enabled", true);
        w.Registry().emplace_or_replace<LogicModuleComponent>(h, c);
    }},
};

// 写出单个实体（含组件与父引用）。
json WriteEntityJSON(const World& world, entt::entity handle) {
    json e;

    if (auto* u = world.Registry().try_get<UuidComponent>(handle)) {
        e["uuid"] = stringra::ToHexId(u->uuid);
    }
    if (auto* n = world.Registry().try_get<NameComponent>(handle)) {
        e["name"] = n->name;
    }

    entt::entity parentHandle = entt::null;
    if (auto* pc = world.Registry().try_get<ParentComponent>(handle)) {
        parentHandle = pc->parent;
    }
    if (parentHandle != entt::null) {
        if (auto* u = world.Registry().try_get<UuidComponent>(parentHandle)) {
            e["parent"] = stringra::ToHexId(u->uuid);
        }
    }

    json comps = json::object();
    for (const auto& key : kWriterKeys) {
        auto it = kWriters.find(key);
        if (it == kWriters.end()) continue;
        auto opt = it->second(world, handle);
        if (opt.has_value()) comps[key] = *opt;
    }
    e["components"] = std::move(comps);
    return e;
}

// 收集子树句柄（根在前，深度优先）。
void CollectSubtree(const World& world, entt::entity handle,
                    std::vector<entt::entity>& out) {
    if (!world.Registry().valid(handle)) return;
    out.push_back(handle);
    if (auto* kids = world.Registry().try_get<ChildrenComponent>(handle)) {
        for (auto kid : kids->children) CollectSubtree(world, kid, out);
    }
}

// 读取实体数组；clearWorld=false 为追加模式（撤销/重做恢复）。
Result<void> ReadEntitiesJSON(const json& in, World& world, bool clearWorld,
                              std::vector<stringra::EntityId>* outRoots) {
    if (clearWorld) world = World{};

    try {
        if (!in.contains("version") || in["version"].get<int>() != 1) {
            return stringra::Error{stringra::ErrorCode::ParseError,
                             "Unsupported scene version (expected 1)"};
        }
        if (!in.contains("entities") || !in["entities"].is_array()) {
            return stringra::Error{stringra::ErrorCode::ParseError,
                             "Scene missing 'entities' array"};
        }

        std::unordered_map<stringra::EntityId, entt::entity> uuidToHandle;
        std::unordered_set<stringra::EntityId> fileUuids;

        // Pass 1：创建实体 + 覆盖 UUID 为文件里的值 + 收集映射
        for (const auto& e : in["entities"]) {
            if (!e.contains("uuid")) continue;
            auto r = stringra::ParseHexId(e["uuid"].get<std::string>());
            if (!r.ok()) continue;
            auto fileUuid = r.value();

            if (fileUuids.count(fileUuid) != 0) {
                STRINGRA_LOG_WARN("scene", "Serialization: duplicate uuid {0} — skipping",
                            stringra::ToHexId(fileUuid));
                continue;
            }
            if (world.FindByUUID(fileUuid).IsValid()) {
                return stringra::Error{stringra::ErrorCode::AlreadyExists,
                                 "Scene entity already exists: " + stringra::ToHexId(fileUuid)};
            }

            Entity ent = world.CreateEntity();
            // 覆盖 CreateEntity 生成的临时 UUID 为文件里的稳定 UUID
            world.Registry().emplace_or_replace<UuidComponent>(
                ent.handle, UuidComponent{fileUuid});
            uuidToHandle[fileUuid] = ent.handle;
            fileUuids.insert(fileUuid);

            if (e.contains("name") && !e["name"].is_null()) {
                ent.SetName(e["name"].get<std::string>());
            }
        }

        // 修正 uuidIndex_：CreateEntity 注册的是 newUuid→handle，现在改成 fileUuid→handle
        world.ReindexAllUUIDs();

        // Pass 2：设置层级（parent 是 UUID hex → 先查快照，再查现有世界）
        for (const auto& e : in["entities"]) {
            if (!e.contains("uuid")) continue;
            auto r = stringra::ParseHexId(e["uuid"].get<std::string>());
            if (!r.ok()) continue;
            auto fileUuid = r.value();
            auto it = uuidToHandle.find(fileUuid);
            if (it == uuidToHandle.end()) continue;
            auto handle = it->second;

            if (e.contains("parent") && !e["parent"].is_null()) {
                auto pr = stringra::ParseHexId(e["parent"].get<std::string>());
                if (pr.ok()) {
                    entt::entity parentHandle = entt::null;
                    stringra::EntityId parentUuid = pr.value();
                    if (auto pit = uuidToHandle.find(parentUuid);
                        pit != uuidToHandle.end()) {
                        parentHandle = pit->second;
                    } else if (auto existing = world.FindByUUID(parentUuid);
                               existing.IsValid()) {
                        parentHandle = existing.handle;
                    }
                    if (parentHandle != entt::null) {
                        Entity child{handle, fileUuid, &world};
                        Entity parent{parentHandle, parentUuid, &world};
                        world.SetParent(child, parent);
                    }
                }
            }
        }

        // Pass 3：读取组件（除了层级/UUID/Name——那些在上两步已经处理了）
        for (const auto& e : in["entities"]) {
            if (!e.contains("uuid")) continue;
            auto r = stringra::ParseHexId(e["uuid"].get<std::string>());
            if (!r.ok()) continue;
            auto fileUuid = r.value();
            auto it = uuidToHandle.find(fileUuid);
            if (it == uuidToHandle.end()) continue;
            auto handle = it->second;

            if (!e.contains("components") || !e["components"].is_object()) continue;

            for (const auto& [compName, compJson] : e["components"].items()) {
                auto rit = kReaders.find(compName);
                if (rit == kReaders.end()) {
                    STRINGRA_LOG_WARN("scene", "Serialization: unknown component '{0}' — skipping", compName);
                    continue;
                }
                try {
                    rit->second(compJson, world, handle);
                } catch (const std::exception& ex) {
                    STRINGRA_LOG_WARN("scene", "Serialization: failed to parse component '{0}' for entity {1}: {2}",
                            compName, stringra::ToHexId(fileUuid), ex.what());
                }
            }
        }

        // 根实体 = 父引用不在本快照中的实体（追加模式的选中恢复用）。
        if (outRoots != nullptr) {
            outRoots->clear();
            for (const auto& e : in["entities"]) {
                if (!e.contains("uuid")) continue;
                auto r = stringra::ParseHexId(e["uuid"].get<std::string>());
                if (!r.ok()) continue;
                const auto fileUuid = r.value();
                if (uuidToHandle.find(fileUuid) == uuidToHandle.end()) continue;

                bool hasParentInSnapshot = false;
                if (e.contains("parent") && !e["parent"].is_null()) {
                    auto pr = stringra::ParseHexId(e["parent"].get<std::string>());
                    if (pr.ok() && fileUuids.count(pr.value()) != 0) {
                        hasParentInSnapshot = true;
                    }
                }
                if (!hasParentInSnapshot) outRoots->push_back(fileUuid);
            }
        }

        return {};
    } catch (const std::exception& ex) {
        return stringra::Error{stringra::ErrorCode::ParseError,
                         std::string("WorldFromJSON failed: ") + ex.what()};
    }
}

} // namespace

// ===========================================================================
// World → JSON
// ===========================================================================

Result<void> WorldToJSON(const World& world, json& out) {
    json entities = json::array();
    const auto view = world.Registry().view<UuidComponent>();

    for (auto handle : view) {
        entities.push_back(WriteEntityJSON(world, handle));
    }

    out["version"]  = 1;
    out["entities"] = std::move(entities);
    return {};
}

// ===========================================================================
// JSON → World
// ===========================================================================

Result<void> WorldFromJSON(const json& in, World& world) {
    return ReadEntitiesJSON(in, world, true, nullptr);
}

Result<void> EntitiesToJSON(const World& world,
                            const std::vector<stringra::EntityId>& roots,
                            json& out) {
    std::vector<entt::entity> handles;
    for (const stringra::EntityId id : roots) {
        const auto entity = world.FindByUUID(id);
        if (!entity.IsValid()) continue;
        CollectSubtree(world, entity.handle, handles);
    }

    json entities = json::array();
    for (const auto handle : handles) {
        entities.push_back(WriteEntityJSON(world, handle));
    }

    out["version"]  = 1;
    out["entities"] = std::move(entities);
    return {};
}

Result<void> EntitiesFromJSON(const json& in, World& world,
                              std::vector<stringra::EntityId>* outRoots) {
    return ReadEntitiesJSON(in, world, false, outRoots);
}

// ===========================================================================
// 文件 IO
// ===========================================================================

Result<void> SaveScene(const World& world, std::string_view path) {
    json j;
    auto r = WorldToJSON(world, j);
    if (!r.ok()) return r;

    const std::string target(path);
    const std::string temp = target + ".tmp";

    try {
        std::filesystem::path targetPath(target);
        if (targetPath.has_parent_path()) {
            std::error_code ec;
            std::filesystem::create_directories(targetPath.parent_path(), ec);
            if (ec) {
                return stringra::Error{stringra::ErrorCode::IoError,
                                 "Failed to create scene directory: " + ec.message(),
                                 target};
            }
        }

        std::ofstream ofs(temp, std::ios::binary);
        if (!ofs.is_open()) {
            return stringra::Error{stringra::ErrorCode::IoError,
                             "Failed to open file for writing",
                             temp};
        }
        ofs << j.dump(4) << std::endl;
        ofs.close();
        if (!ofs) {
            std::error_code ec;
            std::filesystem::remove(temp, ec);
            return stringra::Error{stringra::ErrorCode::IoError, "Failed to write scene file", temp};
        }
    } catch (const std::exception& ex) {
        std::error_code ec;
        std::filesystem::remove(temp, ec);
        return stringra::Error{stringra::ErrorCode::IoError,
                         std::string("SaveScene I/O error: ") + ex.what(),
                         target};
    }

    // 原子写入（AC-13/AC-23）：先写 .tmp，再替换目标文件。
    std::error_code ec;
    std::filesystem::rename(temp, target, ec);
    if (ec) {
        // Windows 不允许 rename 覆盖已存在文件：先删除再 rename。
        std::filesystem::remove(target, ec);
        ec.clear();
        std::filesystem::rename(temp, target, ec);
        if (ec) {
            std::error_code removeEc;
            std::filesystem::remove(temp, removeEc);
            return stringra::Error{stringra::ErrorCode::IoError,
                             "Failed to replace scene file: " + ec.message(),
                             target};
        }
    }
    return {};
}

Result<void> LoadScene(World& world, std::string_view path) {
    try {
        std::ifstream ifs(std::string(path), std::ios::binary);
        if (!ifs.is_open()) {
            return stringra::Error{stringra::ErrorCode::IoError,
                             "Failed to open file for reading",
                             std::string(path)};
        }
        json j;
        ifs >> j;
        return WorldFromJSON(j, world);
    } catch (const std::exception& ex) {
        return stringra::Error{stringra::ErrorCode::ParseError,
                         std::string("LoadScene parse error: ") + ex.what(),
                         std::string(path)};
    }
}

} // namespace stringra::scene
