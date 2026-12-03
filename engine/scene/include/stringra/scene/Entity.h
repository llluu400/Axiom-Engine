#pragma once

#include "stringra/core/Types.h"

#include <entt/entt.hpp>

namespace stringra::scene {

class World;

// 实体句柄：组合 entt::entity（引擎内部标识）+ stringra::EntityId（稳定 UUID）。
// IsValid() 会同时检查 registry 里实体是否真的存在（避免悬挂句柄）。
struct Entity {
    entt::entity handle{entt::null};
    stringra::EntityId uuid = stringra::kInvalidEntityId;
    World*       world = nullptr;

    [[nodiscard]] bool IsValid() const;

    template <typename T>
    [[nodiscard]] T* Get();

    template <typename T>
    [[nodiscard]] const T* Get() const;

    template <typename T>
    T& Add();

    template <typename T>
    [[nodiscard]] bool Has() const;

    // 获取显示名称（没有则返回空字符串）
    [[nodiscard]] std::string GetName() const;

    // 设置显示名称（没有 NameComponent 则自动添加）
    void SetName(std::string name);
};

} // namespace stringra::scene
