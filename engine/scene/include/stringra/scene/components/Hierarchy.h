#pragma once

#include "stringra/core/Types.h"

#include <entt/entt.hpp>

#include <string>
#include <vector>

namespace stringra::scene {

// 层级支撑：父实体句柄。entt::null 表示根节点。
struct ParentComponent {
    entt::entity parent{entt::null};
};

// 层级支撑：子实体列表。父子关系必须双向一致。
struct ChildrenComponent {
    std::vector<entt::entity> children;
};

// UUID 稳定引用（P-06）。每个实体必带，序列化用这个而非 entt::entity。
struct UuidComponent {
    stringra::EntityId uuid = stringra::kInvalidEntityId;
};

// 显示名称（编辑器 Inspector 用，可选）。
struct NameComponent {
    std::string name;
};

} // namespace stringra::scene
