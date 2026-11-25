#include "ax/editor_core/EditorCommands.h"

#include "ax/core/Log.h"
#include "ax/core/Uuid.h"
#include "ax/editor_core/EditorContext.h"
#include "ax/editor_core/Selection.h"

#include "ax/scene/World.h"
#include "ax/scene/components/AudioSourceComponent.h"
#include "ax/scene/components/CameraComponent.h"
#include "ax/scene/components/Hierarchy.h"
#include "ax/scene/components/LightComponents.h"
#include "ax/scene/components/MeshRendererComponent.h"
#include "ax/scene/components/TransformComponent.h"

namespace ax::editor {

namespace {

constexpr double kMergeWindowSeconds = 1.0;

ax::scene::Entity FindEntity(ax::scene::World* world, ax::EntityId id) {
    if (world == nullptr || id == ax::kInvalidEntityId) return {};
    return world->FindByUUID(id);
}

ax::scene::Entity FindParentEntity(ax::scene::World& world, ax::EntityId id) {
    if (id == ax::kInvalidEntityId) return {};
    return world.FindByUUID(id);
}

void SetSelection(EditorContext& ctx, const std::vector<ax::EntityId>& ids) {
    if (ctx.selection == nullptr) return;
    ctx.selection->Clear();
    bool first = true;
    for (const ax::EntityId id : ids) {
        if (ctx.editorWorld == nullptr || !ctx.editorWorld->FindByUUID(id).IsValid()) continue;
        if (first) {
            ctx.selection->Select(id);
            first = false;
        } else {
            ctx.selection->Add(id);
        }
    }
}

void DestroyEntityByUUID(ax::scene::World& world, ax::EntityId id) {
    auto entity = world.FindByUUID(id);
    if (entity.IsValid()) world.DestroyEntity(entity);
}

void ApplyMaterialColor(EditorContext& ctx, ax::AssetId material, glm::vec3 color) {
    if (ctx.materialLookup == nullptr) return;
    if (auto* instance = ctx.materialLookup(material)) {
        instance->albedo = color;
    }
}

} // namespace

// ===========================================================================
// TransformState
// ===========================================================================

TransformState CaptureTransform(ax::scene::World& world, ax::EntityId entity) {
    TransformState state;
    auto target = FindEntity(&world, entity);
    if (!target.IsValid()) return state;
    if (const auto* transform = target.Get<ax::scene::TransformComponent>()) {
        state.position = transform->position;
        state.rotation = transform->rotation;
        state.scale    = transform->scale;
    }
    return state;
}

TransformState TransformState::Capture(ax::scene::World& world, ax::EntityId entity) {
    return CaptureTransform(world, entity);
}

void TransformState::Apply(ax::scene::World& world, ax::EntityId entity) const {
    auto target = FindEntity(&world, entity);
    if (!target.IsValid()) return;
    auto* transform = target.Get<ax::scene::TransformComponent>();
    if (transform == nullptr) transform = &target.Add<ax::scene::TransformComponent>();
    transform->position = position;
    transform->rotation = rotation;
    transform->scale    = scale;
}

// ===========================================================================
// TransformCommand
// ===========================================================================

TransformCommand::TransformCommand(ax::EntityId entity, TransformState before,
                                   TransformState after, std::string name,
                                   bool mergeable)
    : entity_(entity), before_(before), after_(after), name_(std::move(name)),
      mergeable_(mergeable), lastChange_(std::chrono::steady_clock::now()) {}

void TransformCommand::Execute(EditorContext& ctx) {
    if (ctx.editorWorld == nullptr) return;
    after_.Apply(*ctx.editorWorld, entity_);
}

void TransformCommand::Undo(EditorContext& ctx) {
    if (ctx.editorWorld == nullptr) return;
    before_.Apply(*ctx.editorWorld, entity_);
}

bool TransformCommand::TryMerge(const ICommand& next) {
    const auto* other = dynamic_cast<const TransformCommand*>(&next);
    if (other == nullptr || !mergeable_ || other->entity_ != entity_) return false;
    if (!other->mergeable_) return false;

    const auto now = std::chrono::steady_clock::now();
    const double elapsed =
        std::chrono::duration<double>(now - lastChange_).count();
    if (elapsed > kMergeWindowSeconds) return false;

    after_      = other->after_;
    lastChange_ = now;
    return true;
}

// ===========================================================================
// RenameEntityCommand
// ===========================================================================

RenameEntityCommand::RenameEntityCommand(ax::EntityId entity, std::string before,
                                         std::string after)
    : entity_(entity), before_(std::move(before)), after_(std::move(after)) {}

void RenameEntityCommand::Execute(EditorContext& ctx) {
    auto entity = FindEntity(ctx.editorWorld, entity_);
    if (entity.IsValid()) entity.SetName(after_);
}

void RenameEntityCommand::Undo(EditorContext& ctx) {
    auto entity = FindEntity(ctx.editorWorld, entity_);
    if (entity.IsValid()) entity.SetName(before_);
}

// ===========================================================================
// ReparentEntityCommand
// ===========================================================================

ReparentEntityCommand::ReparentEntityCommand(ax::EntityId entity,
                                             ax::EntityId oldParent,
                                             ax::EntityId newParent,
                                             TransformState before,
                                             TransformState after)
    : entity_(entity), oldParent_(oldParent), newParent_(newParent),
      before_(before), after_(after) {
    name_ = newParent_ == ax::kInvalidEntityId ? "Unparent Entity" : "Reparent Entity";
}

void ReparentEntityCommand::Execute(EditorContext& ctx) {
    if (ctx.editorWorld == nullptr) return;
    auto entity = FindEntity(ctx.editorWorld, entity_);
    if (!entity.IsValid()) return;
    ctx.editorWorld->SetParent(entity, FindParentEntity(*ctx.editorWorld, newParent_));
    after_.Apply(*ctx.editorWorld, entity_);
}

void ReparentEntityCommand::Undo(EditorContext& ctx) {
    if (ctx.editorWorld == nullptr) return;
    auto entity = FindEntity(ctx.editorWorld, entity_);
    if (!entity.IsValid()) return;
    ctx.editorWorld->SetParent(entity, FindParentEntity(*ctx.editorWorld, oldParent_));
    before_.Apply(*ctx.editorWorld, entity_);
}

// ===========================================================================
// MaterialAlbedoCommand
// ===========================================================================

MaterialAlbedoCommand::MaterialAlbedoCommand(ax::AssetId material, glm::vec3 before,
                                             glm::vec3 after)
    : material_(material), before_(before), after_(after),
      lastChange_(std::chrono::steady_clock::now()) {}

void MaterialAlbedoCommand::Execute(EditorContext& ctx) {
    ApplyMaterialColor(ctx, material_, after_);
}

void MaterialAlbedoCommand::Undo(EditorContext& ctx) {
    ApplyMaterialColor(ctx, material_, before_);
}

bool MaterialAlbedoCommand::TryMerge(const ICommand& next) {
    const auto* other = dynamic_cast<const MaterialAlbedoCommand*>(&next);
    if (other == nullptr || other->material_ != material_) return false;

    const auto now = std::chrono::steady_clock::now();
    const double elapsed =
        std::chrono::duration<double>(now - lastChange_).count();
    if (elapsed > kMergeWindowSeconds) return false;

    after_      = other->after_;
    lastChange_ = now;
    return true;
}

// ===========================================================================
// CreateEntityCommand
// ===========================================================================

CreateEntityCommand::CreateEntityCommand(CreateEntityDesc desc)
    : desc_(std::move(desc)), uuid_(ax::GenerateEntityId()) {
    name_ = "Create " + desc_.name;
}

void CreateEntityCommand::Execute(EditorContext& ctx) {
    if (ctx.editorWorld == nullptr) return;
    if (ctx.editorWorld->FindByUUID(uuid_).IsValid()) return;

    auto& world = *ctx.editorWorld;
    auto entity = world.CreateEntity(desc_.name);
    if (entity.uuid != uuid_) {
        world.Registry().emplace_or_replace<ax::scene::UuidComponent>(
            entity.handle, ax::scene::UuidComponent{uuid_});
        world.ReindexAllUUIDs();
    }
    entity.uuid = uuid_;

    entity.Add<ax::scene::TransformComponent>();
    if (desc_.meshId != ax::kInvalidAssetId && desc_.meshId != 0) {
        auto& mesh = entity.Add<ax::scene::MeshRendererComponent>();
        mesh.meshUuid     = desc_.meshId;
        mesh.materialUuid = desc_.meshId;
    }
    if (desc_.camera)     entity.Add<ax::scene::CameraComponent>();
    if (desc_.dirLight)   entity.Add<ax::scene::DirectionalLightComponent>();
    if (desc_.pointLight) entity.Add<ax::scene::PointLightComponent>();
    if (desc_.audioSource) entity.Add<ax::scene::AudioSourceComponent>();

    if (desc_.parent != ax::kInvalidEntityId) {
        world.SetParent(entity, FindParentEntity(world, desc_.parent));
    }

    if (ctx.selection != nullptr) ctx.selection->Select(uuid_);
}

void CreateEntityCommand::Undo(EditorContext& ctx) {
    if (ctx.editorWorld == nullptr) return;
    DestroyEntityByUUID(*ctx.editorWorld, uuid_);
    ctx.editorWorld->ApplyPending();
    if (ctx.selection != nullptr) ctx.selection->Remove(uuid_);
}

// ===========================================================================
// DeleteEntitiesCommand
// ===========================================================================

DeleteEntitiesCommand::DeleteEntitiesCommand(nlohmann::json snapshot,
                                             std::vector<ax::EntityId> roots,
                                             std::vector<ax::EntityId> selectionBefore)
    : snapshot_(std::move(snapshot)), roots_(std::move(roots)),
      selectionBefore_(std::move(selectionBefore)) {
    name_ = roots_.size() > 1
        ? "Delete " + std::to_string(roots_.size()) + " Entities"
        : "Delete Entity";
}

void DeleteEntitiesCommand::Execute(EditorContext& ctx) {
    if (ctx.editorWorld == nullptr) return;
    for (const ax::EntityId id : roots_) {
        DestroyEntityByUUID(*ctx.editorWorld, id);
    }
    ctx.editorWorld->ApplyPending();
    if (ctx.selection != nullptr) ctx.selection->Clear();
}

void DeleteEntitiesCommand::Undo(EditorContext& ctx) {
    if (ctx.editorWorld == nullptr || snapshot_.is_null()) return;
    auto restored = ax::scene::EntitiesFromJSON(snapshot_, *ctx.editorWorld, nullptr);
    if (!restored.ok()) {
        AX_LOG_ERROR("editor", "undo delete failed: {}", restored.error().message);
        return;
    }
    SetSelection(ctx, selectionBefore_);
}

// ===========================================================================
// AddEntitiesCommand
// ===========================================================================

AddEntitiesCommand::AddEntitiesCommand(nlohmann::json snapshot,
                                       std::vector<ax::EntityId> roots,
                                       std::vector<ax::EntityId> selectionAfter)
    : snapshot_(std::move(snapshot)), roots_(std::move(roots)),
      selectionAfter_(std::move(selectionAfter)) {
    name_ = "Add Entities";
}

void AddEntitiesCommand::Execute(EditorContext& ctx) {
    if (ctx.editorWorld == nullptr || snapshot_.is_null()) return;
    auto restored = ax::scene::EntitiesFromJSON(snapshot_, *ctx.editorWorld, nullptr);
    if (!restored.ok()) {
        AX_LOG_ERROR("editor", "redo add failed: {}", restored.error().message);
        return;
    }
    SetSelection(ctx, selectionAfter_.empty() ? roots_ : selectionAfter_);
}

void AddEntitiesCommand::Undo(EditorContext& ctx) {
    if (ctx.editorWorld == nullptr) return;
    for (const ax::EntityId id : roots_) {
        DestroyEntityByUUID(*ctx.editorWorld, id);
    }
    ctx.editorWorld->ApplyPending();
    if (ctx.selection != nullptr) ctx.selection->Clear();
}

} // namespace ax::editor
