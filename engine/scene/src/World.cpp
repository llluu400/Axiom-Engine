#include "stringra/scene/World.h"
#include "stringra/core/Log.h"
#include "stringra/core/Uuid.h"

#include "stringra/scene/components/Hierarchy.h"
#include "stringra/scene/components/TransformComponent.h"
#include "stringra/scene/components/MeshRendererComponent.h"
#include "stringra/scene/components/LightComponents.h"
#include "stringra/scene/components/CameraComponent.h"

namespace stringra::scene {

// ===========================================================================
// 构造/析构/拷贝
// ===========================================================================

World::World() = default;

World::~World() {
    // registry 析构时自动清掉所有组件和实体。
    destroyPending_.clear();
    uuidIndex_.clear();
}

World::World(const World& other) {
    // 深拷贝：对每个实体生成新句柄 + 拷贝组件 + 重建 UUID/层级索引。
    // entt 没有整体的 copy 语义（registry copy 是 shallow handle），所以手动遍历。
    std::unordered_map<entt::entity, entt::entity> oldToNew;

    const auto view = other.registry_.view<UuidComponent>();
    for (auto oldHandle : view) {
        // 直接新 registry.emplace 所有已存组件
        auto* oldUuid     = other.registry_.try_get<UuidComponent>(oldHandle);
        auto* oldName     = other.registry_.try_get<NameComponent>(oldHandle);
        auto* oldXform    = other.registry_.try_get<TransformComponent>(oldHandle);
        auto* oldMesh     = other.registry_.try_get<MeshRendererComponent>(oldHandle);
        auto* oldDirLight = other.registry_.try_get<DirectionalLightComponent>(oldHandle);
        auto* oldPtLight  = other.registry_.try_get<PointLightComponent>(oldHandle);
        auto* oldCam      = other.registry_.try_get<CameraComponent>(oldHandle);

        auto newHandle = registry_.create();
        oldToNew[oldHandle] = newHandle;

        // Uuid（沿用原值——克隆是快照，不重新生成 UUID；PIE 时由外部再 Clone 一次）
        if (oldUuid)  registry_.emplace<UuidComponent>(newHandle, *oldUuid);
        if (oldName)  registry_.emplace<NameComponent>(newHandle, *oldName);
        if (oldXform) registry_.emplace<TransformComponent>(newHandle, *oldXform);
        if (oldMesh)  registry_.emplace<MeshRendererComponent>(newHandle, *oldMesh);
        if (oldDirLight) registry_.emplace<DirectionalLightComponent>(newHandle, *oldDirLight);
        if (oldPtLight)  registry_.emplace<PointLightComponent>(newHandle, *oldPtLight);
        if (oldCam)      registry_.emplace<CameraComponent>(newHandle, *oldCam);
    }

    // 重建 UUID 索引
    for (auto& [old, now] : oldToNew) {
        auto* newUuid = registry_.try_get<UuidComponent>(now);
        if (newUuid) uuidIndex_[newUuid->uuid] = now;
    }

    // 重建层级：ParentComponent + ChildrenComponent
    for (auto oldHandle : view) {
        auto* oldParent = other.registry_.try_get<ParentComponent>(oldHandle);
        auto* oldKids   = other.registry_.try_get<ChildrenComponent>(oldHandle);
        auto  newHandle = oldToNew[oldHandle];

        if (oldParent) {
            entt::entity newParent = entt::null;
            auto it = oldToNew.find(oldParent->parent);
            if (it != oldToNew.end()) newParent = it->second;
            registry_.emplace<ParentComponent>(newHandle, ParentComponent{newParent});
        }
        if (oldKids) {
            std::vector<entt::entity> newKids;
            newKids.reserve(oldKids->children.size());
            for (auto oldKid : oldKids->children) {
                auto it = oldToNew.find(oldKid);
                if (it != oldToNew.end()) newKids.push_back(it->second);
            }
            registry_.emplace<ChildrenComponent>(newHandle, ChildrenComponent{std::move(newKids)});
        }
    }
}

World::World(World&& other) noexcept
    : registry_(std::move(other.registry_))
    , uuidIndex_(std::move(other.uuidIndex_))
    , destroyPending_(std::move(other.destroyPending_))
{}

World& World::operator=(const World& other) {
    if (this != &other) {
        // 直接用拷贝构造 + 移动赋值
        World tmp(other);
        *this = std::move(tmp);
    }
    return *this;
}

World& World::operator=(World&& other) noexcept {
    if (this != &other) {
        registry_       = std::move(other.registry_);
        uuidIndex_       = std::move(other.uuidIndex_);
        destroyPending_  = std::move(other.destroyPending_);
    }
    return *this;
}

// ===========================================================================
// 实体生命周期
// ===========================================================================

Entity World::CreateEntity(std::string name) {
    auto handle = registry_.create();
    auto uuid   = stringra::GenerateEntityId();

    registry_.emplace<UuidComponent>(handle, UuidComponent{uuid});
    registry_.emplace<ParentComponent>(handle, ParentComponent{entt::null});
    registry_.emplace<ChildrenComponent>(handle, ChildrenComponent{});

    if (!name.empty()) {
        registry_.emplace<NameComponent>(handle, NameComponent{std::move(name)});
    }

    Entity e{handle, uuid, this};
    RegisterEntity(handle, uuid);
    return e;
}

void World::DestroyEntity(Entity e) {
    if (!registry_.valid(e.handle)) return;

    // 从父节点 ChildrenComponent 里摘掉自己
    if (auto* parent = registry_.try_get<ParentComponent>(e.handle)) {
        if (parent->parent != entt::null) {
            if (auto* kids = registry_.try_get<ChildrenComponent>(parent->parent)) {
                kids->children.erase(
                    std::remove(kids->children.begin(), kids->children.end(), e.handle),
                    kids->children.end()
                );
            }
        }
    }

    // 递归销毁子节点（先 detach 每个子节点的 parent）
    if (auto* kids = registry_.try_get<ChildrenComponent>(e.handle)) {
        for (auto kid : kids->children) {
            Entity child{kid, stringra::kInvalidEntityId, this};
            // 查 UUID
            if (auto* u = registry_.try_get<UuidComponent>(kid)) child.uuid = u->uuid;
            DestroyEntity(child);
        }
    }

    // 帧边界生效：加入销毁队列
    destroyPending_.push_back(e.handle);
    UnregisterEntity(e.uuid);
}

void World::ApplyPending() {
    for (auto handle : destroyPending_) {
        if (registry_.valid(handle)) {
            registry_.destroy(handle);
        }
    }
    destroyPending_.clear();
}

// ===========================================================================
// 层级
// ===========================================================================

void World::SetParent(Entity child, Entity parent) {
    if (!registry_.valid(child.handle)) return;
    if (parent.uuid != stringra::kInvalidEntityId && !registry_.valid(parent.handle)) return;

    // 循环检测：parent 不能是 child 的后代
    if (parent.handle != entt::null) {
        auto current = parent.handle;
        while (current != entt::null) {
            if (current == child.handle) {
                STRINGRA_LOG_WARN("scene", "SetParent: 拒绝循环引用（实体 {0} 不能成为自己的后代）",
                        child.uuid);
                return;
            }
            if (auto* p = registry_.try_get<ParentComponent>(current)) {
                current = p->parent;
            } else {
                break;
            }
        }
    }

    // 先从老父节点摘掉
    if (auto* oldParent = registry_.try_get<ParentComponent>(child.handle)) {
        if (oldParent->parent != entt::null) {
            if (auto* oldKids = registry_.try_get<ChildrenComponent>(oldParent->parent)) {
                oldKids->children.erase(
                    std::remove(oldKids->children.begin(), oldKids->children.end(), child.handle),
                    oldKids->children.end()
                );
            }
        }
    }

    // 再挂到新父节点
    auto& pc = registry_.get_or_emplace<ParentComponent>(child.handle);
    pc.parent = parent.handle;

    if (parent.handle != entt::null) {
        auto& cc = registry_.get_or_emplace<ChildrenComponent>(parent.handle);
        cc.children.push_back(child.handle);
    }
}

void World::DetachFromParent(Entity child) {
    SetParent(child, Entity{entt::null, stringra::kInvalidEntityId, this});
}

Entity World::GetParent(Entity child) const {
    if (auto* pc = registry_.try_get<ParentComponent>(child.handle)) {
        if (pc->parent != entt::null) {
            stringra::EntityId uuid = stringra::kInvalidEntityId;
            if (auto* u = registry_.try_get<UuidComponent>(pc->parent)) uuid = u->uuid;
            return Entity{pc->parent, uuid, const_cast<World*>(this)};
        }
    }
    return Entity{};
}

std::vector<Entity> World::GetChildren(Entity parent) const {
    std::vector<Entity> result;
    if (auto* cc = registry_.try_get<ChildrenComponent>(parent.handle)) {
        result.reserve(cc->children.size());
        for (auto kid : cc->children) {
            stringra::EntityId uuid = stringra::kInvalidEntityId;
            if (auto* u = registry_.try_get<UuidComponent>(kid)) uuid = u->uuid;
            result.push_back(Entity{kid, uuid, const_cast<World*>(this)});
        }
    }
    return result;
}

std::size_t World::ChildCount(Entity parent) const {
    if (auto* cc = registry_.try_get<ChildrenComponent>(parent.handle)) {
        return cc->children.size();
    }
    return 0;
}

// ===========================================================================
// 查询 / 辅助
// ===========================================================================

Entity World::FindByUUID(stringra::EntityId uuid) const {
    auto it = uuidIndex_.find(uuid);
    if (it == uuidIndex_.end()) return Entity{};
    auto handle = it->second;
    if (!registry_.valid(handle)) return Entity{};
    return Entity{handle, uuid, const_cast<World*>(this)};
}

std::size_t World::EntityCount() const {
    return registry_.view<UuidComponent>().size();
}

void World::RegisterEntity(entt::entity handle, stringra::EntityId uuid) {
    uuidIndex_[uuid] = handle;
}

void World::UnregisterEntity(stringra::EntityId uuid) {
    uuidIndex_.erase(uuid);
}

void World::ReindexAllUUIDs() {
    uuidIndex_.clear();
    for (auto handle : registry_.view<UuidComponent>()) {
        if (auto* u = registry_.try_get<UuidComponent>(handle)) {
            if (u->uuid != stringra::kInvalidEntityId) {
                uuidIndex_[u->uuid] = handle;
            }
        }
    }
}

} // namespace stringra::scene
