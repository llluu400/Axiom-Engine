#pragma once

#include "ax/core/Types.h"

#include <algorithm>
#include <vector>

namespace ax::editor {

// 编辑器选择集：有序集合 + 主选中（最后加入的那个）。
// 只存稳定 UUID，不存 entt 句柄，因此实体删除后无需清理悬挂引用。
class Selection {
public:
    void Clear() { ids_.clear(); }

    void Select(ax::EntityId id) {
        if (id == ax::kInvalidEntityId) { Clear(); return; }
        ids_.clear();
        ids_.push_back(id);
    }

    void Add(ax::EntityId id) {
        if (id == ax::kInvalidEntityId) return;
        if (!IsSelected(id)) ids_.push_back(id);
    }

    void Remove(ax::EntityId id) {
        ids_.erase(std::remove(ids_.begin(), ids_.end(), id), ids_.end());
    }

    void Toggle(ax::EntityId id) {
        if (IsSelected(id)) Remove(id); else Add(id);
    }

    [[nodiscard]] bool IsSelected(ax::EntityId id) const {
        return std::find(ids_.begin(), ids_.end(), id) != ids_.end();
    }

    [[nodiscard]] bool IsEmpty() const { return ids_.empty(); }
    [[nodiscard]] std::size_t Size() const { return ids_.size(); }

    // 主选中 = 最后加入的实体；空集返回 kInvalidEntityId。
    [[nodiscard]] ax::EntityId Primary() const {
        return ids_.empty() ? ax::kInvalidEntityId : ids_.back();
    }

    [[nodiscard]] const std::vector<ax::EntityId>& All() const { return ids_; }

private:
    std::vector<ax::EntityId> ids_;
};

} // namespace ax::editor
