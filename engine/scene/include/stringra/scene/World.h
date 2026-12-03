#pragma once

#include "stringra/core/Result.h"
#include "stringra/core/Types.h"

#include "stringra/scene/Entity.h"
#include "stringra/scene/components/Hierarchy.h"

#include <entt/entt.hpp>

#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

namespace stringra::scene {

// 组件类型枚举，用于序列化注册表（避免 typeid 依赖）。
enum class ComponentType : std::uint8_t {
    None = 0,
    Transform,
    Parent,
    Children,
    Uuid,
    Name,
    MeshRenderer,
    DirectionalLight,
    PointLight,
    Camera,
};

class World {
public:
    World();
    World(const World& other);   // 深拷贝（P-05，PIE 隔离用）
    World(World&& other) noexcept;

    World& operator=(const World& other);
    World& operator=(World&& other) noexcept;

    ~World();

    // ---------------------------------------------------------------------------
    // 实体生命周期
    // ---------------------------------------------------------------------------
    Entity CreateEntity(std::string name = "Entity");
    void   DestroyEntity(Entity e);   // 帧边界生效（P-08），DestroyPending 队列

    // ---------------------------------------------------------------------------
    // 组件操作（直接代理到 entt::registry）
    // ---------------------------------------------------------------------------
    template <typename T>
    T& AddComponent(Entity e) {
        return registry_.emplace_or_replace<T>(e.handle);
    }

    template <typename T>
    T* GetComponent(Entity e) {
        if (!registry_.valid(e.handle)) return nullptr;
        return registry_.try_get<T>(e.handle);
    }

    template <typename T>
    const T* GetComponent(Entity e) const {
        if (!registry_.valid(e.handle)) return nullptr;
        return registry_.try_get<T>(e.handle);
    }

    template <typename T>
    bool HasComponent(Entity e) const {
        return registry_.valid(e.handle) && registry_.all_of<T>(e.handle);
    }

    // ---------------------------------------------------------------------------
    // 层级
    // ---------------------------------------------------------------------------
    void SetParent(Entity child, Entity parent);
    void DetachFromParent(Entity child);
    Entity GetParent(Entity child) const;
    std::vector<Entity> GetChildren(Entity parent) const;
    std::size_t          ChildCount(Entity parent) const;

    // ---------------------------------------------------------------------------
    // 查询
    // ---------------------------------------------------------------------------
    [[nodiscard]] Entity FindByUUID(stringra::EntityId uuid) const;
    [[nodiscard]] std::size_t EntityCount() const;

    // ---------------------------------------------------------------------------
    // entt 底层访问
    // ---------------------------------------------------------------------------
    [[nodiscard]] entt::registry&       Registry()       { return registry_; }
    [[nodiscard]] const entt::registry& Registry() const { return registry_; }

    // ---------------------------------------------------------------------------
    // 帧边界：清空 DestroyPending，完成真正的实体销毁（P-08）。
    // ---------------------------------------------------------------------------
    void ApplyPending();

    // 用当前所有实体的 UuidComponent.uuid 重建 uuidIndex_。
    // 序列化/克隆后组件内 UUID 可能变了，需要同步索引。
    void ReindexAllUUIDs();

private:
    entt::registry registry_;
    std::unordered_map<stringra::EntityId, entt::entity> uuidIndex_;
    std::vector<entt::entity>                      destroyPending_;

    // 内部辅助：注册 UUID 索引
    void RegisterEntity(entt::entity handle, stringra::EntityId uuid);
    void UnregisterEntity(stringra::EntityId uuid);
};

// ---------------------------------------------------------------------------
// Entity 模板实现（依赖 World，必须 inline）
// ---------------------------------------------------------------------------

template <typename T>
T* Entity::Get() {
    return world ? world->GetComponent<T>(*this) : nullptr;
}

template <typename T>
const T* Entity::Get() const {
    return world ? world->GetComponent<T>(*this) : nullptr;
}

template <typename T>
T& Entity::Add() {
    return world->AddComponent<T>(*this);
}

template <typename T>
bool Entity::Has() const {
    return world && world->HasComponent<T>(*this);
}

} // namespace stringra::scene
