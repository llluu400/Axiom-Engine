#pragma once

#include "stringra/core/Types.h"

#include <algorithm>
#include <vector>

namespace stringra::editor {

// 编辑器选择集：有序集合 + 主选中（最后加入的那个）。
// 只存稳定 UUID，不存 entt 句柄，因此实体删除后无需清理悬挂引用。
class Selection {
public:
    void Clear() { ids_.clear(); }

    void Select(stringra::EntityId id) {
        if (id == stringra::kInvalidEntityId) { Clear(); return; }
        ids_.clear();
        ids_.push_back(id);
    }

    void Add(stringra::EntityId id) {
        if (id == stringra::kInvalidEntityId) return;
        if (!IsSelected(id)) ids_.push_back(id);
    }

    void Remove(stringra::EntityId id) {
        ids_.erase(std::remove(ids_.begin(), ids_.end(), id), ids_.end());
    }

    void Toggle(stringra::EntityId id) {
        if (IsSelected(id)) Remove(id); else Add(id);
    }

    [[nodiscard]] bool IsSelected(stringra::EntityId id) const {
        return std::find(ids_.begin(), ids_.end(), id) != ids_.end();
    }

    [[nodiscard]] bool IsEmpty() const { return ids_.empty(); }
    [[nodiscard]] std::size_t Size() const { return ids_.size(); }

    // 主选中 = 最后加入的实体；空集返回 kInvalidEntityId。
    [[nodiscard]] stringra::EntityId Primary() const {
        return ids_.empty() ? stringra::kInvalidEntityId : ids_.back();
    }

    [[nodiscard]] const std::vector<stringra::EntityId>& All() const { return ids_; }

private:
    std::vector<stringra::EntityId> ids_;
};

} // namespace stringra::editor
