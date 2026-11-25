#pragma once

#include "ax/editor_core/CommandStack.h"

#include "ax/core/Types.h"
#include "ax/math/Math.h"
#include "ax/scene/Serialization.h"

#include <chrono>
#include <string>
#include <vector>

namespace ax::scene {
class World;
}

namespace ax::editor {

// 实体局部 TRS 快照。
struct TransformState {
    glm::vec3 position{0.0f};
    glm::quat rotation{1.0f, 0.0f, 0.0f, 0.0f};
    glm::vec3 scale{1.0f};

    [[nodiscard]] static TransformState Capture(ax::scene::World& world,
                                                ax::EntityId entity);
    void Apply(ax::scene::World& world, ax::EntityId entity) const;
};

// 变换编辑（Gizmo / Inspector）。同一实体的连续编辑在 1 秒内合并为一条撤销。
class TransformCommand final : public ICommand {
public:
    TransformCommand(ax::EntityId entity, TransformState before, TransformState after,
                     std::string name = "Edit Transform", bool mergeable = true);

    std::string_view GetName() const override { return name_; }
    void Execute(EditorContext& ctx) override;
    void Undo(EditorContext& ctx) override;
    bool TryMerge(const ICommand& next) override;
    [[nodiscard]] bool IsMergeable() const override { return mergeable_; }

    [[nodiscard]] ax::EntityId Entity() const { return entity_; }

private:
    ax::EntityId   entity_ = ax::kInvalidEntityId;
    TransformState before_{};
    TransformState after_{};
    std::string    name_;
    bool           mergeable_ = true;
    std::chrono::steady_clock::time_point lastChange_{};
};

// 重命名。
class RenameEntityCommand final : public ICommand {
public:
    RenameEntityCommand(ax::EntityId entity, std::string before, std::string after);

    std::string_view GetName() const override { return "Rename Entity"; }
    void Execute(EditorContext& ctx) override;
    void Undo(EditorContext& ctx) override;

private:
    ax::EntityId entity_ = ax::kInvalidEntityId;
    std::string  before_;
    std::string  after_;
};

// 换父 / 解除父子（同时恢复局部 TRS）。
class ReparentEntityCommand final : public ICommand {
public:
    ReparentEntityCommand(ax::EntityId entity, ax::EntityId oldParent,
                          ax::EntityId newParent, TransformState before,
                          TransformState after);

    std::string_view GetName() const override { return name_; }
    void Execute(EditorContext& ctx) override;
    void Undo(EditorContext& ctx) override;

private:
    ax::EntityId   entity_ = ax::kInvalidEntityId;
    ax::EntityId   oldParent_ = ax::kInvalidEntityId;
    ax::EntityId   newParent_ = ax::kInvalidEntityId;
    TransformState before_{};
    TransformState after_{};
    std::string    name_ = "Reparent Entity";
};

// 材质 albedo 颜色（材质实例由 GpuResourceCache 持有，经 ctx.materialLookup 访问）。
class MaterialAlbedoCommand final : public ICommand {
public:
    MaterialAlbedoCommand(ax::AssetId material, glm::vec3 before, glm::vec3 after);

    std::string_view GetName() const override { return "Change Material Color"; }
    void Execute(EditorContext& ctx) override;
    void Undo(EditorContext& ctx) override;
    bool TryMerge(const ICommand& next) override;
    [[nodiscard]] bool IsMergeable() const override { return true; }

private:
    ax::AssetId material_ = 0;
    glm::vec3   before_{0.0f};
    glm::vec3   after_{0.0f};
    std::chrono::steady_clock::time_point lastChange_{};
};

// 层级 Create 菜单的实体描述。
struct CreateEntityDesc {
    std::string  name = "Entity";
    ax::AssetId  meshId = 0;
    bool         camera = false;
    bool         dirLight = false;
    bool         pointLight = false;
    bool         audioSource = false;
    ax::EntityId parent = ax::kInvalidEntityId;
};

class CreateEntityCommand final : public ICommand {
public:
    explicit CreateEntityCommand(CreateEntityDesc desc);

    std::string_view GetName() const override { return name_; }
    void Execute(EditorContext& ctx) override;
    void Undo(EditorContext& ctx) override;

    [[nodiscard]] ax::EntityId CreatedEntity() const { return uuid_; }

private:
    CreateEntityDesc desc_;
    ax::EntityId     uuid_ = ax::kInvalidEntityId;
    std::string      name_;
};

// 删除子树：Execute 销毁、Undo 按 JSON 快照恢复。
class DeleteEntitiesCommand final : public ICommand {
public:
    DeleteEntitiesCommand(nlohmann::json snapshot, std::vector<ax::EntityId> roots,
                          std::vector<ax::EntityId> selectionBefore);

    std::string_view GetName() const override { return name_; }
    void Execute(EditorContext& ctx) override;
    void Undo(EditorContext& ctx) override;

private:
    nlohmann::json         snapshot_;
    std::vector<ax::EntityId> roots_;
    std::vector<ax::EntityId> selectionBefore_;
    std::string            name_;
};

// 追加子树（Duplicate 等已应用操作入栈，或重做时从快照恢复）。
class AddEntitiesCommand final : public ICommand {
public:
    AddEntitiesCommand(nlohmann::json snapshot, std::vector<ax::EntityId> roots,
                       std::vector<ax::EntityId> selectionAfter = {});

    std::string_view GetName() const override { return name_; }
    void Execute(EditorContext& ctx) override;
    void Undo(EditorContext& ctx) override;

private:
    nlohmann::json            snapshot_;
    std::vector<ax::EntityId> roots_;
    std::vector<ax::EntityId> selectionAfter_;
    std::string               name_;
};

// 取实体局部 TRS（无 Transform 时返回单位状态）。
[[nodiscard]] TransformState CaptureTransform(ax::scene::World& world,
                                               ax::EntityId entity);

} // namespace ax::editor
