#include "ax/scene/Entity.h"
#include "ax/scene/World.h"

#include "ax/scene/components/Hierarchy.h"

namespace ax::scene {

bool Entity::IsValid() const {
    if (!world) return false;
    if (handle == entt::null) return false;
    return world->Registry().valid(handle);
}

std::string Entity::GetName() const {
    if (!IsValid()) return {};
    if (auto* nc = world->Registry().try_get<NameComponent>(handle)) return nc->name;
    return {};
}

void Entity::SetName(std::string name) {
    if (!IsValid()) return;
    world->Registry().emplace_or_replace<NameComponent>(handle, NameComponent{std::move(name)});
}

} // namespace ax::scene
