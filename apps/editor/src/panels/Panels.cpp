#include "panels/Panels.h"

#include "stringra/assets/AssetDatabase.h"
#include "stringra/assets/AssetMeta.h"
#include "stringra/core/Path.h"
#include "stringra/core/Uuid.h"
#include "stringra/editor_core/Picking.h"
#include "stringra/render/IRenderDevice.h"
#include "stringra/scene/Serialization.h"
#include "stringra/scene/components/AudioSourceComponent.h"
#include "stringra/scene/components/Hierarchy.h"
#include "stringra/scene/components/LightComponents.h"
#include "stringra/scene/components/LogicModuleComponent.h"
#include "stringra/scene/components/MeshRendererComponent.h"
#include "stringra/scene/components/PhysicsComponents.h"
#include "stringra/scene/components/TransformComponent.h"
#include "stringra/scene/components/CameraComponent.h"

#if defined(STRINGRA_NET_AVAILABLE)
#include "stringra/net/NetworkRuntime.h"
#endif

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iterator>

namespace stringra::editor {

namespace {

constexpr const char* kLevelNames[] = {"Trace", "Debug", "Info", "Warn", "Error", "Critical"};

ImVec4 LevelColor(stringra::LogLevel level) {
    switch (level) {
        case stringra::LogLevel::Trace:    return ImVec4(0.60f, 0.60f, 0.60f, 1.0f);
        case stringra::LogLevel::Debug:    return ImVec4(0.55f, 0.75f, 1.00f, 1.0f);
        case stringra::LogLevel::Info:     return ImVec4(0.85f, 0.85f, 0.85f, 1.0f);
        case stringra::LogLevel::Warn:     return ImVec4(1.00f, 0.80f, 0.30f, 1.0f);
        case stringra::LogLevel::Error:    return ImVec4(1.00f, 0.40f, 0.35f, 1.0f);
        case stringra::LogLevel::Critical: return ImVec4(1.00f, 0.25f, 0.25f, 1.0f);
        default:                     return ImVec4(1.0f, 1.0f, 1.0f, 1.0f);
    }
}

const char* LevelLabel(stringra::LogLevel level) {
    const int index = static_cast<int>(level);
    if (index < 0 || index >= static_cast<int>(std::size(kLevelNames))) return "?";
    return kLevelNames[index];
}

// ===========================================================================
// Inspector 编辑辅助（M5-3）：所有非法输入拒绝写回并记录 warning。
// ===========================================================================

bool ReadVec3(const char* label, glm::vec3& value, const char* format = "%.3f") {
    float v[3] = {value.x, value.y, value.z};
    if (!ImGui::InputFloat3(label, v, format)) return false;
    if (!std::isfinite(v[0]) || !std::isfinite(v[1]) || !std::isfinite(v[2])) {
        STRINGRA_LOG_WARN("editor", "rejected non-finite input for '{}'", label);
        return false;
    }
    value = glm::vec3(v[0], v[1], v[2]);
    return true;
}

bool ReadRotationEuler(glm::quat& rotation) {
    glm::vec3 degrees = glm::degrees(glm::eulerAngles(rotation));
    if (!ReadVec3("Rotation (deg)", degrees)) return false;
    rotation = glm::normalize(glm::quat(glm::radians(degrees)));
    return true;
}

// 缩放必须为正：负缩放会翻转法线，零缩放使矩阵不可逆（拾取/法线矩阵失效）。
bool ReadPositiveScale(glm::vec3& scale) {
    glm::vec3 candidate = scale;
    if (!ReadVec3("Scale", candidate)) return false;
    if (candidate.x <= 0.0f || candidate.y <= 0.0f || candidate.z <= 0.0f) {
        STRINGRA_LOG_WARN("editor", "rejected non-positive scale ({}, {}, {})",
                    candidate.x, candidate.y, candidate.z);
        return false;
    }
    scale = candidate;
    return true;
}

bool ReadPositiveDirection(glm::vec3& direction) {
    glm::vec3 candidate = direction;
    if (!ReadVec3("Direction", candidate)) return false;
    const float length = glm::length(candidate);
    if (length < 1e-6f) {
        STRINGRA_LOG_WARN("editor", "rejected zero-length light direction");
        return false;
    }
    direction = candidate / length;
    return true;
}

bool ReadFloatMin(const char* label, float& value, float minValue, const char* format = "%.3f") {
    float v = value;
    if (!ImGui::InputFloat(label, &v, 0.0f, 0.0f, format)) return false;
    if (!std::isfinite(v)) {
        STRINGRA_LOG_WARN("editor", "rejected non-finite input for '{}'", label);
        return false;
    }
    value = std::max(v, minValue);
    return true;
}

bool ReadColor(const char* label, glm::vec3& color) {
    float v[3] = {color.x, color.y, color.z};
    if (!ImGui::ColorEdit3(label, v)) return false;
    if (!std::isfinite(v[0]) || !std::isfinite(v[1]) || !std::isfinite(v[2])) {
        STRINGRA_LOG_WARN("editor", "rejected non-finite input for '{}'", label);
        return false;
    }
    color = glm::vec3(v[0], v[1], v[2]);
    return true;
}

// ===========================================================================
// 资源拖放（M5-4）：Asset Browser 与 Inspector 共用的 payload。
// ===========================================================================

constexpr const char* kAssetPayload = "STRINGRA_ASSET";

struct AssetDragPayload {
    stringra::AssetId   id   = 0;
    std::uint8_t  type = 0;  // static_cast<std::uint8_t>(stringra::AssetType)
};

const stringra::AssetMeta* FindAsset(const EditorContext& ctx, stringra::AssetId id) {
    return ctx.assets != nullptr ? ctx.assets->Find(id) : nullptr;
}

bool IsAssetMissing(const EditorContext& ctx, stringra::AssetId id) {
    const stringra::AssetMeta* meta = FindAsset(ctx, id);
    return meta != nullptr && meta->missing;
}

std::string AssetDisplayName(const EditorContext& ctx, stringra::AssetId id,
                             std::string_view fallback) {
    if (id == stringra::kInvalidAssetId) return std::string(fallback);
    if (const auto* builtin = FindBuiltinMeshById(id)) return std::string(builtin->name);
    if (id == DefaultMaterialId()) return "Default";
    if (const stringra::AssetMeta* meta = FindAsset(ctx, id)) {
        std::string name = GetFileName(meta->sourcePath);
        if (meta->missing) name += " [missing]";
        return name;
    }
    return std::string(fallback);
}

void DrawAssetDragSource(const EditorContext& ctx, stringra::AssetId id, stringra::AssetType type,
                         std::string_view label) {
    if (!ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) return;
    AssetDragPayload payload;
    payload.id   = id;
    payload.type = static_cast<std::uint8_t>(type);
    ImGui::SetDragDropPayload(kAssetPayload, &payload, sizeof(payload));
    ImGui::Text("%s", std::string(label).c_str());
    if (const stringra::AssetMeta* meta = FindAsset(ctx, id)) {
        ImGui::TextDisabled("%s", meta->sourcePath.c_str());
    }
    ImGui::EndDragDropSource();
}

// Inspector 资源槽：显示当前资源，接受同类型 Asset Browser 拖放。
bool AssetSlot(EditorContext& ctx, const char* label, stringra::AssetId& id,
               stringra::AssetType expected, std::string_view sourceEntity) {
    ImGui::PushID(label);
    ImGui::TextUnformatted(label);

    const std::string name = AssetDisplayName(ctx, id, "<drop asset here>");
    ImGui::Button(name.c_str(), ImVec2(-1.0f, 0.0f));
    if (ImGui::IsItemHovered()) {
        if (const stringra::AssetMeta* meta = FindAsset(ctx, id)) {
            ImGui::SetTooltip("%s\n%s", meta->sourcePath.c_str(),
                              meta->missing ? "source file missing" : "drag to replace");
        } else {
            ImGui::SetTooltip("从 Asset Browser 拖入");
        }
    }

    bool changed = false;
    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPayload)) {
            if (payload->DataSize == static_cast<int>(sizeof(AssetDragPayload))) {
                AssetDragPayload dropped{};
                std::memcpy(&dropped, payload->Data, sizeof(dropped));
                if (dropped.type == static_cast<std::uint8_t>(expected)) {
                    id = dropped.id;
                    changed = true;
                    ctx.sceneDirty = true;
                    STRINGRA_LOG_INFO("editor", "{} slot <- {} ({})", label,
                                AssetDisplayName(ctx, dropped.id, "?"),
                                ToHexId(dropped.id));
                } else {
                    STRINGRA_LOG_WARN("editor", "{} slot rejected asset {} (type {})", label,
                                ToHexId(dropped.id), static_cast<int>(dropped.type));
                }
            }
        }
        ImGui::EndDragDropTarget();
    }
    if (IsAssetMissing(ctx, id)) {
        ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.35f, 1.0f), "source file missing");
    }
    (void)sourceEntity;
    ImGui::PopID();
    return changed;
}

// 搜索用：ASCII 大小写无关比较（实体名基本都是 ASCII）。
std::string ToLowerCopy(std::string_view text) {
    std::string out(text);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

bool MeshCombo(EditorContext& ctx, stringra::AssetId& meshUuid) {
    const std::string preview = AssetDisplayName(ctx, meshUuid, "Unknown");
    bool changed = false;
    if (ImGui::BeginCombo("Mesh", preview.c_str())) {
        for (const auto& info : BuiltinMeshCatalog()) {
            const bool selected = info.id == meshUuid;
            if (ImGui::Selectable(std::string(info.name).c_str(), selected)) {
                meshUuid = info.id;
                changed = true;
            }
            if (selected) ImGui::SetItemDefaultFocus();
        }
        if (ctx.assets != nullptr) {
            for (const stringra::AssetMeta& meta : ctx.assets->All()) {
                if (meta.type != stringra::AssetType::Mesh) continue;
                const bool selected = meta.id == meshUuid;
                const std::string label = GetFileName(meta.sourcePath) +
                                          "##mesh:" + ToHexId(meta.id);
                if (ImGui::Selectable(label.c_str(), selected)) {
                    meshUuid = meta.id;
                    changed = true;
                }
                if (selected) ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
    return changed;
}

bool MaterialCombo(EditorContext& ctx, stringra::AssetId& materialUuid) {
    const std::string preview = AssetDisplayName(ctx, materialUuid, "Unknown");
    bool changed = false;
    if (ImGui::BeginCombo("Material", preview.c_str())) {
        const bool defaultSelected = materialUuid == DefaultMaterialId();
        if (ImGui::Selectable("Default", defaultSelected)) {
            materialUuid = DefaultMaterialId();
            changed = true;
        }
        if (defaultSelected) ImGui::SetItemDefaultFocus();
        for (const auto& info : BuiltinMeshCatalog()) {
            const bool selected = materialUuid == info.id;
            if (ImGui::Selectable(std::string(info.name).c_str(), selected)) {
                materialUuid = info.id;
                changed = true;
            }
            if (selected) ImGui::SetItemDefaultFocus();
        }
        if (ctx.assets != nullptr) {
            for (const stringra::AssetMeta& meta : ctx.assets->All()) {
                if (meta.type != stringra::AssetType::Material) continue;
                const bool selected = meta.id == materialUuid;
                const std::string label = GetFileName(meta.sourcePath) +
                                          "##mat:" + ToHexId(meta.id);
                if (ImGui::Selectable(label.c_str(), selected)) {
                    materialUuid = meta.id;
                    changed = true;
                }
                if (selected) ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
    return changed;
}

} // namespace

// ===========================================================================
// MenuBar
// ===========================================================================

void MenuBarPanel::OnDraw(stringra::editor::EditorContext& ctx) {
    if (!ImGui::BeginMainMenuBar()) return;

    if (ImGui::BeginMenu("File")) {
        if (ImGui::MenuItem("New Scene", "Ctrl+N")) { if (onNewScene) onNewScene(); }
        if (ImGui::MenuItem("Open Scene", "Ctrl+O")) { if (onLoadScene) onLoadScene(); }
        if (ImGui::MenuItem("Save Scene", "Ctrl+S")) { if (onSaveScene) onSaveScene(); }
        if (ImGui::MenuItem("Save Scene As...", "Ctrl+Shift+S")) {
            if (onSaveSceneAs) onSaveSceneAs();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Open Project...")) { if (onOpenProject) onOpenProject(); }
        const bool hasRecent = recentProjects != nullptr && !recentProjects->empty();
        if (ImGui::BeginMenu("Open Recent", hasRecent)) {
            for (const auto& path : *recentProjects) {
                const std::string label =
                    std::filesystem::path(path).filename().string() + "##recent:" + path;
                const bool exists = std::filesystem::exists(path);
                if (ImGui::MenuItem(label.c_str(), nullptr, false, exists)) {
                    if (onOpenRecentProject) onOpenRecentProject(path);
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("%s%s", path.c_str(),
                                      exists ? "" : "\n(file not found)");
                }
            }
            ImGui::EndMenu();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Exit")) { if (onExit) onExit(); }
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Edit")) {
        auto& commands = ctx.commands;
        const bool canUndo = commands != nullptr && commands->CanUndo() && !ctx.playActive;
        const bool canRedo = commands != nullptr && commands->CanRedo() && !ctx.playActive;

        std::string undoLabel = "Undo";
        if (canUndo) {
            const auto name = commands->GetUndoName();
            if (!name.empty()) undoLabel += " " + std::string(name);
        }
        std::string redoLabel = "Redo";
        if (canRedo) {
            const auto name = commands->GetRedoName();
            if (!name.empty()) redoLabel += " " + std::string(name);
        }

        if (ImGui::MenuItem(undoLabel.c_str(), "Ctrl+Z", false, canUndo)) {
            commands->Undo(ctx);
        }
        if (ImGui::MenuItem(redoLabel.c_str(), "Ctrl+Y", false, canRedo)) {
            commands->Redo(ctx);
        }
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Play")) {
        const bool active = ctx.playActive;
        const bool paused = ctx.playPaused;
        const bool canPlay = static_cast<bool>(onPlay);
        if (ImGui::MenuItem(active ? "Resume" : "Play", "F5", false, canPlay)) {
            if (onPlay) onPlay();
        }
        if (ImGui::MenuItem(paused ? "Resume" : "Pause", "F6", false, active)) {
            if (onPause) onPause();
        }
        if (ImGui::MenuItem("Stop", "F7", false, active)) {
            if (onStop) onStop();
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Physics Debug Draw", nullptr, ctx.showPhysicsDebug)) {
            if (ctx.setPhysicsDebugDraw) ctx.setPhysicsDebugDraw(!ctx.showPhysicsDebug);
        }
        if (ImGui::MenuItem("Build & Reload Module", nullptr,
                            false, static_cast<bool>(onBuildAndReloadModule))) {
            if (onBuildAndReloadModule) onBuildAndReloadModule();
        }
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("View")) {
        ImGui::Separator();
        if (ImGui::MenuItem("Write Stats", "Ctrl+Shift+F", false,
                            static_cast<bool>(onWriteStats))) {
            if (onWriteStats) onWriteStats();
        }
        for (auto& [name, flag] : panelToggles) {
            ImGui::MenuItem(name, nullptr, flag);
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Reset Layout")) { if (onResetLayout) onResetLayout(); }
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Help")) {
        if (ImGui::MenuItem("About Stringra")) ImGui::OpenPopup("About Stringra");
        ImGui::EndMenu();
    }

    if (ImGui::BeginPopupModal("About Stringra", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("Stringra M7 - editor");
        ImGui::TextDisabled("ImGui docking + D3D11 viewport + Physics / Audio / Logic modules");
        ImGui::Separator();
        if (ImGui::Button("Close")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    // 右侧状态
    const std::string right = ctx.project != nullptr
        ? ctx.project->Name() + (ctx.sceneDirty ? " *" : "")
        : std::string("No project");
    const float textWidth = ImGui::CalcTextSize(right.c_str()).x;
    ImGui::SameLine(ImGui::GetWindowWidth() - textWidth - 16.0f);
    ImGui::TextDisabled("%s", right.c_str());

    ImGui::EndMainMenuBar();
}

// ===========================================================================
// Hierarchy
// ===========================================================================

void HierarchyPanel::CreateEntity(stringra::editor::EditorContext& ctx,
                                  std::string_view name,
                                  stringra::EntityId meshId,
                                  bool camera,
                                  bool dirLight,
                                  bool pointLight,
                                  stringra::EntityId parent,
                                  bool audioSource) {
    if (ctx.editorWorld == nullptr) return;

    stringra::editor::CreateEntityDesc desc;
    desc.name        = std::string(name);
    desc.meshId      = meshId;
    desc.camera      = camera;
    desc.dirLight    = dirLight;
    desc.pointLight  = pointLight;
    desc.audioSource = audioSource;
    desc.parent      = parent;

    if (ctx.commands != nullptr) {
        ctx.commands->Execute(ctx,
            std::make_unique<stringra::editor::CreateEntityCommand>(desc));
    } else {
        auto entity = ctx.editorWorld->CreateEntity(desc.name);
        entity.Add<stringra::scene::TransformComponent>();

        if (meshId != stringra::kInvalidEntityId) {
            auto& mr = entity.Add<stringra::scene::MeshRendererComponent>();
            mr.meshUuid     = meshId;
            // 复用网格 UUID 作为内置材质键，缓存里按内置 ID 取调色板
            mr.materialUuid = meshId;
        }
        if (camera)     entity.Add<stringra::scene::CameraComponent>();
        if (dirLight)   entity.Add<stringra::scene::DirectionalLightComponent>();
        if (pointLight) entity.Add<stringra::scene::PointLightComponent>();
        if (audioSource) entity.Add<stringra::scene::AudioSourceComponent>();

        if (parent != stringra::kInvalidEntityId) {
            const auto parentEntity = ctx.editorWorld->FindByUUID(parent);
            if (parentEntity.IsValid()) ctx.editorWorld->SetParent(entity, parentEntity);
        }
        ctx.selection->Select(entity.uuid);
        ctx.sceneDirty = true;
    }
    ctx.sceneVersion++;
}

void HierarchyPanel::DrawCreateMenu(stringra::editor::EditorContext& ctx, stringra::scene::Entity parent) {
    if (ctx.playActive) {
        ImGui::TextDisabled("Disabled during Play");
        return;
    }
    const auto make = [&](const char* label, std::string_view name, stringra::EntityId mesh,
                          bool cam, bool dir, bool point) {
        if (!ImGui::MenuItem(label)) return;
        CreateEntity(ctx, name, mesh, cam, dir, point, parent.uuid);
    };

    const BuiltinMeshInfo* cube   = FindBuiltinMesh("Cube");
    const BuiltinMeshInfo* sphere = FindBuiltinMesh("Sphere");
    const BuiltinMeshInfo* plane  = FindBuiltinMesh("Plane");

    if (ImGui::MenuItem("Empty")) CreateEntity(ctx, "Empty", stringra::kInvalidEntityId, false, false, false, parent.uuid);
    ImGui::Separator();
    make("Cube", "Cube", cube ? cube->id : stringra::kInvalidEntityId, false, false, false);
    make("Sphere", "Sphere", sphere ? sphere->id : stringra::kInvalidEntityId, false, false, false);
    make("Plane", "Plane", plane ? plane->id : stringra::kInvalidEntityId, false, false, false);
    ImGui::Separator();
    make("Camera", "Camera", stringra::kInvalidEntityId, true, false, false);
    make("Directional Light", "Directional Light", stringra::kInvalidEntityId, false, true, false);
    make("Point Light", "Point Light", stringra::kInvalidEntityId, false, false, true);
    make("Audio Source", "Audio Source", stringra::kInvalidEntityId, false, false, false);
}

// ===========================================================================
// Hierarchy（M5-2）：搜索 / 拖拽换父 / 复制 / 解除父子
// ===========================================================================

bool HierarchyPanel::IsInSubtree(const stringra::scene::Entity& node,
                                 const stringra::scene::Entity& root) const {
    if (!node.IsValid() || !root.IsValid() || root.world == nullptr) return false;
    auto current = node;
    while (current.IsValid()) {
        if (current.handle == root.handle) return true;
        current = root.world->GetParent(current);
    }
    return false;
}

void HierarchyPanel::ReparentPreservingWorld(stringra::editor::EditorContext& ctx,
                                             const stringra::scene::Entity& child,
                                             const stringra::scene::Entity& newParent) {
    auto* world = ctx.editorWorld;
    if (world == nullptr || !child.IsValid()) return;

    // 循环检测：新父不能是 child 自身或其后代。
    if (newParent.IsValid() && IsInSubtree(newParent, child)) {
        STRINGRA_LOG_WARN("editor", "reparent rejected: '{}' is inside the subtree of '{}'",
                    newParent.GetName(), child.GetName());
        return;
    }
    if (newParent.handle == world->GetParent(child).handle) return;

    const stringra::EntityId oldParentId = world->GetParent(child).uuid;
    const auto before = stringra::editor::CaptureTransform(*world, child.uuid);

    // 先算世界矩阵，再换成新父的局部矩阵，最后才改层级。
    const glm::mat4 childWorld = ComputeEntityWorldMatrix(*world, child);
    glm::mat4 parentWorld(1.0f);
    if (newParent.IsValid()) parentWorld = ComputeEntityWorldMatrix(*world, newParent);
    const glm::mat4 local = ComputeLocalMatrixUnderParent(childWorld, parentWorld);

    world->SetParent(child, newParent);

    glm::vec3 scale(1.0f);
    glm::vec3 translation(0.0f);
    glm::quat rotation(1.0f, 0.0f, 0.0f, 0.0f);
    if (!DecomposeTRS(local, translation, rotation, scale)) {
        STRINGRA_LOG_WARN("editor", "reparent: matrix decomposition failed for '{}'", child.GetName());
    }
    auto target = child;   // Add() 非 const，用副本写入
    auto* transform = target.Get<stringra::scene::TransformComponent>();
    if (transform == nullptr) transform = &target.Add<stringra::scene::TransformComponent>();
    transform->position = translation;
    transform->rotation = rotation;
    transform->scale     = scale;

    if (ctx.commands != nullptr) {
        ctx.commands->PushExecuted(
            ctx, std::make_unique<stringra::editor::ReparentEntityCommand>(
                     child.uuid, oldParentId, newParent.uuid,
                     before, stringra::editor::CaptureTransform(*world, child.uuid)));
    }
    ctx.sceneDirty = true;
    ctx.sceneVersion++;
}

stringra::scene::Entity HierarchyPanel::CopySubtree(stringra::editor::EditorContext& ctx,
                                              const stringra::scene::Entity& source,
                                              const stringra::scene::Entity& newParent) {
    auto* world = ctx.editorWorld;
    if (world == nullptr || !source.IsValid()) return {};

    const std::string name = source.GetName().empty() ? "Entity" : source.GetName();
    auto clone = world->CreateEntity(name);

    if (auto* transform = source.Get<stringra::scene::TransformComponent>()) {
        clone.Add<stringra::scene::TransformComponent>() = *transform;
    } else {
        clone.Add<stringra::scene::TransformComponent>();
    }
    if (auto* mesh = source.Get<stringra::scene::MeshRendererComponent>()) {
        clone.Add<stringra::scene::MeshRendererComponent>() = *mesh;
    }
    if (auto* camera = source.Get<stringra::scene::CameraComponent>()) {
        clone.Add<stringra::scene::CameraComponent>() = *camera;
    }
    if (auto* light = source.Get<stringra::scene::DirectionalLightComponent>()) {
        clone.Add<stringra::scene::DirectionalLightComponent>() = *light;
    }
    if (auto* light = source.Get<stringra::scene::PointLightComponent>()) {
        clone.Add<stringra::scene::PointLightComponent>() = *light;
    }
    if (auto* audio = source.Get<stringra::scene::AudioSourceComponent>()) {
        clone.Add<stringra::scene::AudioSourceComponent>() = *audio;
    }

    if (newParent.IsValid()) world->SetParent(clone, newParent);
    for (const auto& child : world->GetChildren(source)) CopySubtree(ctx, child, clone);
    return clone;
}

stringra::scene::Entity HierarchyPanel::DuplicateEntity(stringra::editor::EditorContext& ctx,
                                                  const stringra::scene::Entity& source) {
    auto* world = ctx.editorWorld;
    if (world == nullptr || !source.IsValid()) return {};

    const auto parent = world->GetParent(source);
    auto clone = CopySubtree(ctx, source, parent);
    if (!clone.IsValid()) return {};

    const std::string base = source.GetName().empty() ? "Entity" : source.GetName();
    clone.SetName(base + " (Copy)");
    ctx.selection->Select(clone.uuid);

    if (ctx.commands != nullptr) {
        nlohmann::json snapshot;
        if (stringra::scene::EntitiesToJSON(*world, {clone.uuid}, snapshot).ok()) {
            ctx.commands->PushExecuted(
                ctx, std::make_unique<stringra::editor::AddEntitiesCommand>(
                         std::move(snapshot), std::vector<stringra::EntityId>{clone.uuid},
                         std::vector<stringra::EntityId>{clone.uuid}));
        }
    }
    ctx.sceneDirty = true;
    ctx.sceneVersion++;
    return clone;
}

void HierarchyPanel::DuplicateSelected(stringra::editor::EditorContext& ctx) {
    if (ctx.editorWorld == nullptr || ctx.selection == nullptr) return;
    const auto entity = ctx.editorWorld->FindByUUID(ctx.selection->Primary());
    if (!entity.IsValid()) return;
    DuplicateEntity(ctx, entity);
}

void HierarchyPanel::DrawEntityContextMenu(stringra::editor::EditorContext& ctx,
                                           const stringra::scene::Entity& entity,
                                           const std::string& label) {
    if (!ImGui::BeginPopupContextItem("##hierarchy_ctx")) return;

    if (ImGui::BeginMenu("Create")) {
        DrawCreateMenu(ctx, entity);
        ImGui::EndMenu();
    }
    if (ImGui::MenuItem("Rename", nullptr, false, !ctx.playActive)) {
        renaming_     = entity;
        renameBuffer_ = label;
        openRename_   = true;
    }
    if (ImGui::MenuItem("Duplicate", "Ctrl+D", false, !ctx.playActive)) {
        DuplicateEntity(ctx, entity);
    }
    const bool hasParent = ctx.editorWorld->GetParent(entity).IsValid();
    if (ImGui::MenuItem("Unparent", nullptr, false, hasParent && !ctx.playActive)) {
        ReparentPreservingWorld(ctx, entity, {});
    }
    if (ImGui::MenuItem("Delete", nullptr, false, !ctx.playActive)) {
        const auto children = ctx.editorWorld->GetChildren(entity);
        if (!children.empty()) {
            STRINGRA_LOG_WARN("editor", "deleting '{}' also destroys {} child entities",
                        label, children.size());
        }
        if (ctx.commands != nullptr) {
            nlohmann::json snapshot;
            if (stringra::scene::EntitiesToJSON(*ctx.editorWorld, {entity.uuid}, snapshot).ok()) {
                ctx.commands->Execute(
                    ctx, std::make_unique<stringra::editor::DeleteEntitiesCommand>(
                             std::move(snapshot), std::vector<stringra::EntityId>{entity.uuid},
                             ctx.selection->All()));
            }
        } else {
            ctx.editorWorld->DestroyEntity(entity);
            ctx.selection->Remove(entity.uuid);
        }
        ctx.sceneDirty = true;
        ctx.sceneVersion++;
    }
    ImGui::EndPopup();
}

void HierarchyPanel::DrawEntityDragDrop(stringra::editor::EditorContext& ctx,
                                        const stringra::scene::Entity& entity,
                                        const std::string& label) {
    if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) {
        const stringra::EntityId payload = entity.uuid;
        ImGui::SetDragDropPayload("STRINGRA_HIERARCHY_ENTITY", &payload, sizeof(payload));
        ImGui::TextUnformatted(label.c_str());
        ImGui::EndDragDropSource();
    }
    if (ImGui::BeginDragDropTarget()) {
        if (const ImGuiPayload* incoming = ImGui::GetDragDropPayload();
            incoming != nullptr && incoming->IsDataType("STRINGRA_HIERARCHY_ENTITY")) {
            const stringra::EntityId sourceId = *static_cast<const stringra::EntityId*>(incoming->Data);
            const auto source = ctx.editorWorld->FindByUUID(sourceId);
            // 自己拖到自己 / 拖进自己的子树都是非法目标：不接收，避免破坏层级。
            if (source.IsValid() && source.handle != entity.handle &&
                !IsInSubtree(entity, source) && !ctx.playActive) {
                ImGui::AcceptDragDropPayload("STRINGRA_HIERARCHY_ENTITY");
                ReparentPreservingWorld(ctx, source, entity);
            }
        }
        ImGui::EndDragDropTarget();
    }
}

void HierarchyPanel::DrawSearchResults(stringra::editor::EditorContext& ctx) {
    auto* world = ctx.editorWorld;
    if (world == nullptr) return;

    const std::string query = ToLowerCopy(searchBuffer_);

    // 先收集匹配结果，再绘制：右键 Duplicate/Delete 会改动 registry，
    // 不能边迭代 entt view 边修改。
    std::vector<stringra::scene::Entity> matches;
    for (auto handle : world->Registry().view<stringra::scene::UuidComponent>()) {
        stringra::scene::Entity entity;
        entity.handle = handle;
        entity.world  = world;
        if (const auto* uuid = world->GetComponent<stringra::scene::UuidComponent>(entity)) {
            entity.uuid = uuid->uuid;
        }
        const std::string name = entity.GetName().empty() ? "Entity" : entity.GetName();
        if (ToLowerCopy(name).find(query) == std::string::npos) continue;
        matches.push_back(entity);
    }

    for (const auto& entity : matches) {
        const std::string name = entity.GetName().empty() ? "Entity" : entity.GetName();
        ImGui::PushID(static_cast<int>(entity.uuid & 0x7FFFFFFF));
        const bool selected = ctx.selection->IsSelected(entity.uuid);
        if (ImGui::Selectable(name.c_str(), selected)) {
            if (ImGui::GetIO().KeyCtrl) {
                ctx.selection->Toggle(entity.uuid);
            } else {
                ctx.selection->Select(entity.uuid);
            }
        }
        DrawEntityDragDrop(ctx, entity, name);
        DrawEntityContextMenu(ctx, entity, name);
        ImGui::PopID();
    }
    if (matches.empty()) {
        ImGui::TextDisabled("No matching entities");
    } else {
        ImGui::TextDisabled("%zu match(es)", matches.size());
    }
}

void HierarchyPanel::DrawEntityNode(stringra::editor::EditorContext& ctx,
                                    const stringra::scene::Entity& entity) {
    if (!entity.IsValid() || ctx.editorWorld == nullptr) return;

    const std::string label = entity.GetName().empty() ? "Entity" : entity.GetName();

    ImGuiTreeNodeFlags flags =
        ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanFullWidth;
    if (ctx.selection->IsSelected(entity.uuid)) {
        flags |= ImGuiTreeNodeFlags_Selected;
    }
    const auto children = ctx.editorWorld->GetChildren(entity);
    if (children.empty()) flags |= ImGuiTreeNodeFlags_Leaf;

    ImGui::PushID(static_cast<int>(entity.uuid & 0x7FFFFFFF));
    const bool open = ImGui::TreeNodeEx(label.c_str(), flags);
    if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
        ctx.selection->Select(entity.uuid);
    }
    DrawEntityDragDrop(ctx, entity, label);
    DrawEntityContextMenu(ctx, entity, label);

    if (open) {
        for (const auto& child : children) DrawEntityNode(ctx, child);
        ImGui::TreePop();
    }
    ImGui::PopID();
}

void HierarchyPanel::OnDraw(stringra::editor::EditorContext& ctx) {
    if (!visible_) return;
    ImGui::Begin(GetName(), &visible_);

    if (ImGui::Button("Create")) {
        if (!ctx.playActive) ImGui::OpenPopup("##create_root");
    }
    ImGui::SameLine();
    ImGui::TextDisabled("%zu entities", ctx.editorWorld ? ctx.editorWorld->EntityCount() : 0);

    // M5-2 按名搜索（大小写无关）
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##hierarchy_search", "Search entities...",
                             searchBuffer_, sizeof(searchBuffer_));
    ImGui::Separator();

    if (ImGui::BeginPopup("##create_root")) {
        DrawCreateMenu(ctx, {});
        ImGui::EndPopup();
    }

    if (ctx.editorWorld == nullptr) {
        ImGui::TextDisabled("No world");
    } else if (searchBuffer_[0] != '\0') {
        DrawSearchResults(ctx);
    } else {
        // 只从根实体开始递归；先收集根列表，避免绘制期间创建/删除实体
        // 使 entt view 迭代失效。
        std::vector<stringra::scene::Entity> roots;
        for (auto handle : ctx.editorWorld->Registry().view<stringra::scene::UuidComponent>()) {
            stringra::scene::Entity entity;
            entity.handle = handle;
            entity.world  = ctx.editorWorld;
            if (const auto* uuid = ctx.editorWorld->GetComponent<stringra::scene::UuidComponent>(entity)) {
                entity.uuid = uuid->uuid;
            }
            if (ctx.editorWorld->GetParent(entity).IsValid()) continue;
            roots.push_back(entity);
        }
        for (const auto& entity : roots) DrawEntityNode(ctx, entity);

        // 空白处右键 → 根级创建
        if (ImGui::BeginPopupContextWindow("##hierarchy_bg",
                ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems)) {
            if (ImGui::BeginMenu("Create")) {
                DrawCreateMenu(ctx, {});
                ImGui::EndMenu();
            }
            ImGui::EndPopup();
        }
    }

    // 重命名弹窗
    if (openRename_) {
        ImGui::OpenPopup("Rename Entity");
        openRename_ = false;
    }
    if (ImGui::BeginPopupModal("Rename Entity", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        char buffer[128];
        std::snprintf(buffer, sizeof(buffer), "%s", renameBuffer_.c_str());
        if (ImGui::InputText("Name", buffer, sizeof(buffer)) ) {
            renameBuffer_ = buffer;
        }
        if (ImGui::Button("OK")) {
            if (renaming_.IsValid() && !ctx.playActive) {
                const std::string before = std::string(renaming_.GetName());
                renaming_.SetName(renameBuffer_);
                if (ctx.commands != nullptr) {
                    ctx.commands->PushExecuted(
                        ctx, std::make_unique<stringra::editor::RenameEntityCommand>(
                                 renaming_.uuid, before, renameBuffer_));
                }
                ctx.sceneDirty = true;
                ctx.sceneVersion++;
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    // 全局快捷键（Ctrl+D / Delete / F2）由 EditorApp 统一处理，避免面板隐藏时失效。

    ImGui::End();
}

// ===========================================================================
// Viewport
// ===========================================================================

void ViewportPanel::ReleaseTarget(stringra::render::IRenderDevice& device) {
    if (renderTarget_ != stringra::render::kInvalidRenderTarget) {
        device.DestroyRenderTarget(renderTarget_);
        renderTarget_ = stringra::render::kInvalidRenderTarget;
    }
    if (colorTexture_ != stringra::render::kInvalidTexture) {
        device.DestroyTexture(colorTexture_);
        colorTexture_ = stringra::render::kInvalidTexture;
    }
    if (depthTexture_ != stringra::render::kInvalidTexture) {
        device.DestroyTexture(depthTexture_);
        depthTexture_ = stringra::render::kInvalidTexture;
    }
}

void ViewportPanel::EnsureTarget(stringra::render::IRenderDevice& device, int width, int height) {
    width  = std::max(width, 1);
    height = std::max(height, 1);
    ReleaseTarget(device);

    stringra::render::TextureDesc colorDesc;
    colorDesc.width        = static_cast<std::uint32_t>(width);
    colorDesc.height       = static_cast<std::uint32_t>(height);
    colorDesc.format       = stringra::render::TextureFormat::RGBA8;
    colorDesc.renderTarget = true;
    colorDesc.debugName    = "ViewportColor";

    stringra::render::TextureDesc depthDesc;
    depthDesc.width      = static_cast<std::uint32_t>(width);
    depthDesc.height     = static_cast<std::uint32_t>(height);
    depthDesc.format     = stringra::render::TextureFormat::DepthStencil;
    depthDesc.debugName  = "ViewportDepth";

    auto colorResult = device.CreateTexture2D(colorDesc);
    if (!colorResult) {
        STRINGRA_LOG_ERROR("editor", "viewport color texture failed: {}", colorResult.error().message);
        return;
    }
    auto depthResult = device.CreateTexture2D(depthDesc);
    if (!depthResult) {
        STRINGRA_LOG_ERROR("editor", "viewport depth texture failed: {}", depthResult.error().message);
        return;
    }

    colorTexture_ = colorResult.value();
    depthTexture_ = depthResult.value();

    auto rtResult = device.CreateRenderTarget(colorTexture_, depthTexture_, "ViewportRT");
    if (!rtResult) {
        STRINGRA_LOG_ERROR("editor", "viewport render target failed: {}", rtResult.error().message);
        return;
    }
    renderTarget_ = rtResult.value();
}

namespace {

int GizmoAxisIndex(stringra::editor::GizmoAxis axis) {
    switch (axis) {
        case stringra::editor::GizmoAxis::X: return 0;
        case stringra::editor::GizmoAxis::Y: return 1;
        case stringra::editor::GizmoAxis::Z: return 2;
        default: return -1;
    }
}

ImU32 GizmoAxisColor(stringra::editor::GizmoAxis axis, bool highlight) {
    const int alpha = highlight ? 255 : 200;
    switch (axis) {
        case stringra::editor::GizmoAxis::X: return IM_COL32(235, 80, 80, alpha);
        case stringra::editor::GizmoAxis::Y: return IM_COL32(110, 220, 110, alpha);
        case stringra::editor::GizmoAxis::Z: return IM_COL32(100, 150, 255, alpha);
        default: return IM_COL32(200, 200, 200, alpha);
    }
}

// 世界空间位移 → 父空间局部位移（Gizmo 本地/世界坐标共用）。
glm::vec3 WorldDeltaToParentLocal(stringra::scene::World& world,
                                  const stringra::scene::Entity& entity,
                                  const glm::vec3& worldDelta) {
    const auto parent = world.GetParent(entity);
    if (!parent.IsValid()) return worldDelta;

    glm::mat3 basis(stringra::editor::ComputeEntityWorldMatrix(world, parent));
    for (int i = 0; i < 3; ++i) {
        if (glm::length(basis[i]) > 1e-6f) basis[i] = glm::normalize(basis[i]);
    }
    return glm::inverse(basis) * worldDelta;
}

} // namespace

void ViewportPanel::DrawGizmoOverlay(stringra::editor::EditorContext& ctx,
                                     float itemMinX, float itemMinY) {
    if (ctx.playActive || ctx.editorWorld == nullptr || ctx.selection == nullptr ||
        ctx.camera == nullptr || ctx.selection->IsEmpty()) {
        return;
    }

    auto entity = ctx.editorWorld->FindByUUID(ctx.selection->Primary());
    if (!entity.IsValid() || entity.Get<stringra::scene::TransformComponent>() == nullptr) return;

    const float aspect = static_cast<float>(width_) / static_cast<float>(height_);
    const auto camera = ctx.camera->BuildCamera();
    const auto layout = stringra::editor::BuildGizmoLayout(
        stringra::editor::ComputeEntityWorldMatrix(*ctx.editorWorld, entity), gizmoSpace_);
    const auto screens = stringra::editor::BuildAxisScreens(
        camera, aspect, layout, static_cast<float>(width_), static_cast<float>(height_),
        90.0f);

    ImDrawList* drawList = ImGui::GetForegroundDrawList();

    if (gizmoMode_ == stringra::editor::GizmoMode::Rotate) {
        if (const auto origin = stringra::editor::ProjectToScreen(
                camera, aspect, layout.origin, static_cast<float>(width_),
                static_cast<float>(height_))) {
            drawList->AddCircle(
                ImVec2(itemMinX + origin->x, itemMinY + origin->y), 90.0f,
                IM_COL32(220, 220, 220, 170), 64, 1.5f);
        }
    }

    for (const auto& screen : screens) {
        if (!screen.visible) continue;
        const bool highlight = gizmoDragging_ && screen.axis == gizmoAxis_;
        const ImU32 color = GizmoAxisColor(screen.axis, highlight);
        const ImVec2 a(itemMinX + screen.start.x, itemMinY + screen.start.y);
        const ImVec2 b(itemMinX + screen.end.x, itemMinY + screen.end.y);
        drawList->AddLine(a, b, color, highlight ? 3.5f : 2.0f);

        if (gizmoMode_ == stringra::editor::GizmoMode::Scale) {
            drawList->AddRectFilled(ImVec2(b.x - 4.0f, b.y - 4.0f),
                                    ImVec2(b.x + 4.0f, b.y + 4.0f), color);
        } else {
            drawList->AddCircleFilled(b, highlight ? 6.0f : 4.5f, color, 12);
        }
    }
}

bool ViewportPanel::HandleGizmo(stringra::editor::EditorContext& ctx, float itemMinX,
                                float itemMinY, float mouseX, float mouseY,
                                bool imageHovered, bool overToolbar) {
    (void)itemMinX;
    (void)itemMinY;
    if (ctx.playActive) {
        gizmoDragging_ = false;
        gizmoAxis_     = stringra::editor::GizmoAxis::None;
        return false;
    }
    if (ctx.editorWorld == nullptr || ctx.selection == nullptr ||
        ctx.camera == nullptr || ctx.selection->IsEmpty()) {
        gizmoDragging_ = false;
        gizmoAxis_     = stringra::editor::GizmoAxis::None;
        return false;
    }

    auto entity = ctx.editorWorld->FindByUUID(ctx.selection->Primary());
    if (!entity.IsValid() || entity.Get<stringra::scene::TransformComponent>() == nullptr) {
        return false;
    }

    ImGuiIO& io = ImGui::GetIO();
    if ((imageHovered || hovered_) && !overToolbar && !io.WantTextInput) {
        if (ImGui::IsKeyPressed(ImGuiKey_G, false)) gizmoMode_ = stringra::editor::GizmoMode::Translate;
        if (ImGui::IsKeyPressed(ImGuiKey_R, false)) gizmoMode_ = stringra::editor::GizmoMode::Rotate;
        if (ImGui::IsKeyPressed(ImGuiKey_S, false)) gizmoMode_ = stringra::editor::GizmoMode::Scale;
    }

    const float aspect = static_cast<float>(width_) / static_cast<float>(height_);
    const auto camera  = ctx.camera->BuildCamera();
    const auto worldMatrix = stringra::editor::ComputeEntityWorldMatrix(*ctx.editorWorld, entity);
    const auto liveLayout  = stringra::editor::BuildGizmoLayout(worldMatrix, gizmoSpace_);

    if (gizmoDragging_) {
        if (ctx.selection->Primary() != gizmoEntity_) {
            gizmoDragging_ = false;
            return false;
        }

        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            gizmoBefore_.Apply(*ctx.editorWorld, gizmoEntity_);
            gizmoDragging_ = false;
            gizmoAxis_     = stringra::editor::GizmoAxis::None;
            return true;
        }

        auto* transform = entity.Get<stringra::scene::TransformComponent>();
        const int axisIndex = GizmoAxisIndex(gizmoAxis_);
        if (transform == nullptr || axisIndex < 0) return false;

        if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            const auto ray = stringra::editor::MakePickRay(
                camera, aspect, mouseX, mouseY,
                static_cast<float>(width_), static_cast<float>(height_));
            const glm::vec3 viewDirection = glm::normalize(
                gizmoStartLayout_.origin - camera.position);

            switch (gizmoMode_) {
                case stringra::editor::GizmoMode::Translate: {
                    const auto startRay = stringra::editor::MakePickRay(
                        camera, aspect, gizmoStartMouse_.x, gizmoStartMouse_.y,
                        static_cast<float>(width_), static_cast<float>(height_));
                    const auto startDrag = stringra::editor::ComputeTranslateDelta(
                        startRay, gizmoStartLayout_.origin,
                        gizmoStartLayout_.axis[axisIndex], viewDirection);
                    const auto nowDrag = stringra::editor::ComputeTranslateDelta(
                        ray, gizmoStartLayout_.origin,
                        gizmoStartLayout_.axis[axisIndex], viewDirection);

                    float delta = nowDrag.alongAxis - startDrag.alongAxis;
                    if (io.KeyShift) {
                        delta = stringra::editor::SnapScalar(delta, stringra::editor::kGizmoTranslateSnap);
                    }
                    const glm::vec3 worldDelta = gizmoStartLayout_.axis[axisIndex] * delta;
                    const glm::vec3 localDelta =
                        WorldDeltaToParentLocal(*ctx.editorWorld, entity, worldDelta);
                    transform->position = gizmoBefore_.position + localDelta;
                    break;
                }
                case stringra::editor::GizmoMode::Rotate: {
                    float angle = stringra::editor::ComputeScreenAngleDelta(
                        gizmoOriginScreen_, gizmoStartMouse_, glm::vec2(mouseX, mouseY));
                    if (io.KeyShift) {
                        angle = stringra::editor::SnapScalar(angle, stringra::editor::kGizmoRotateSnapDeg);
                    }
                    const glm::quat deltaRotation = glm::angleAxis(
                        glm::radians(angle), gizmoStartLayout_.axis[axisIndex]);
                    transform->rotation = gizmoSpace_ == stringra::editor::GizmoSpace::World
                        ? glm::normalize(deltaRotation * gizmoBefore_.rotation)
                        : glm::normalize(gizmoBefore_.rotation * deltaRotation);
                    break;
                }
                case stringra::editor::GizmoMode::Scale: {
                    float factor = stringra::editor::ComputeScaleFactor(
                        gizmoOriginScreen_, gizmoAxisEndScreen_, gizmoStartMouse_,
                        glm::vec2(mouseX, mouseY));
                    if (io.KeyShift) {
                        factor = stringra::editor::SnapScalar(factor, stringra::editor::kGizmoScaleSnap);
                    }
                    transform->scale = gizmoBefore_.scale;
                    transform->scale[axisIndex] = std::max(
                        0.01f, gizmoBefore_.scale[axisIndex] * factor);
                    break;
                }
            }
            return true;
        }

        if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
            const auto after = stringra::editor::CaptureTransform(*ctx.editorWorld, gizmoEntity_);
            if (ctx.commands != nullptr) {
                std::string name = "Edit Transform";
                switch (gizmoMode_) {
                    case stringra::editor::GizmoMode::Translate: name = "Move Entity"; break;
                    case stringra::editor::GizmoMode::Rotate:    name = "Rotate Entity"; break;
                    case stringra::editor::GizmoMode::Scale:     name = "Scale Entity"; break;
                }
                ctx.commands->PushExecuted(
                    ctx, std::make_unique<stringra::editor::TransformCommand>(
                             gizmoEntity_, gizmoBefore_, after, name, false));
            }
            ctx.sceneDirty = true;
            ctx.sceneVersion++;
            gizmoDragging_ = false;
            gizmoAxis_     = stringra::editor::GizmoAxis::None;
            return true;
        }
        return true;
    }

    if (imageHovered && !overToolbar &&
        ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !io.KeyAlt) {
        const auto axis = stringra::editor::PickGizmoAxis(
            camera, aspect, liveLayout, static_cast<float>(width_),
            static_cast<float>(height_), glm::vec2(mouseX, mouseY), 8.0f);
        if (axis != stringra::editor::GizmoAxis::None) {
            const auto screens = stringra::editor::BuildAxisScreens(
                camera, aspect, liveLayout, static_cast<float>(width_),
                static_cast<float>(height_), 90.0f);
            gizmoDragging_     = true;
            gizmoAxis_         = axis;
            gizmoEntity_       = entity.uuid;
            gizmoBefore_       = stringra::editor::CaptureTransform(*ctx.editorWorld, entity.uuid);
            gizmoStartLayout_  = liveLayout;
            gizmoStartMouse_   = glm::vec2(mouseX, mouseY);
            gizmoOriginScreen_ = glm::vec2(mouseX, mouseY);
            for (const auto& screen : screens) {
                if (screen.axis == axis) {
                    gizmoOriginScreen_ = screen.start;
                    gizmoAxisEndScreen_ = screen.end;
                }
            }
            // 让选择逻辑忽略本次按下。
            pressOnImage_ = false;
            dragPending_  = false;
            dragActive_   = false;
            return true;
        }
    }

    return false;
}

void ViewportPanel::OnRender(stringra::editor::EditorContext& ctx) {
    if (!visible_ || ctx.renderDevice == nullptr || resources_ == nullptr) return;
    if (width_ <= 0 || height_ <= 0) return;
    if (renderTarget_ == stringra::render::kInvalidRenderTarget) {
        EnsureTarget(*ctx.renderDevice, width_, height_);
        if (renderTarget_ == stringra::render::kInvalidRenderTarget) return;
    }

    auto& device = *ctx.renderDevice;
    device.BindRenderTarget(renderTarget_);
    device.SetViewport(0.0f, 0.0f,
                       static_cast<float>(width_), static_cast<float>(height_));
    device.ClearBackbuffer(0.10f, 0.11f, 0.13f, 1.0f, 1.0f);
    RenderWorldToCurrentTarget(ctx, *resources_,
                               static_cast<float>(width_) / static_cast<float>(height_));
    device.BindBackbuffer();
}

void ViewportPanel::OnDraw(stringra::editor::EditorContext& ctx) {
    if (!visible_) return;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::Begin(GetName(), &visible_, ImGuiWindowFlags_NoScrollbar);
    ImGui::PopStyleVar();

    hovered_ = ImGui::IsWindowHovered();

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const int w = std::max(1, static_cast<int>(avail.x));
    const int h = std::max(1, static_cast<int>(avail.y));
    if (w != width_ || h != height_) {
        width_  = w;
        height_ = h;
        if (ctx.renderDevice != nullptr) EnsureTarget(*ctx.renderDevice, w, h);
    }

    if (colorTexture_ != stringra::render::kInvalidTexture && ctx.renderDevice != nullptr) {
        void* srv = ctx.renderDevice->GetNativeTextureView(colorTexture_);
        const ImTextureID texId = reinterpret_cast<ImTextureID>(srv);
        ImGui::Image(texId, ImVec2(static_cast<float>(w), static_cast<float>(h)));

        // ---- M5-1 视口选择 + M6-4 Gizmo（Gizmo 优先消费鼠标）----
        const ImVec2 itemMin = ImGui::GetItemRectMin();
        const ImGuiIO& io    = ImGui::GetIO();
        const bool imageHovered = ImGui::IsItemHovered();
        const float mouseX = io.MousePos.x - itemMin.x;
        const float mouseY = io.MousePos.y - itemMin.y;
        const bool overToolbar = mouseX >= 0.0f && mouseY >= 0.0f &&
                                 mouseY < 64.0f && mouseX < 760.0f;

        const bool gizmoConsumed = HandleGizmo(
            ctx, itemMin.x, itemMin.y, mouseX, mouseY, imageHovered, overToolbar);

        if (!gizmoConsumed) {
            if (imageHovered && !overToolbar &&
                ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !io.KeyAlt) {
                pressOnImage_ = true;
                dragPending_  = true;
                dragActive_   = false;
                additive_     = io.KeyCtrl;
                dragStartX_   = mouseX;
                dragStartY_   = mouseY;
            }

            if (dragPending_ && ImGui::IsMouseDown(ImGuiMouseButton_Left) && !dragActive_) {
                const float dx = mouseX - dragStartX_;
                const float dy = mouseY - dragStartY_;
                if (dx * dx + dy * dy > 16.0f) dragActive_ = true;
            }

            if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
                if (dragPending_ && ctx.editorWorld != nullptr && ctx.selection != nullptr &&
                    ctx.camera != nullptr) {
                    const auto camera = ctx.camera->BuildCamera();
                    const float aspect = static_cast<float>(width_) / static_cast<float>(height_);
                    const stringra::editor::PickMeshLookup lookup =
                        [this](stringra::EntityId id) -> const stringra::render::Mesh* {
                            return resources_ != nullptr ? resources_->GetOrLoadMesh(id) : nullptr;
                        };

                    if (dragActive_) {
                        const float x0 = std::min(dragStartX_, mouseX);
                        const float x1 = std::max(dragStartX_, mouseX);
                        const float y0 = std::min(dragStartY_, mouseY);
                        const float y1 = std::max(dragStartY_, mouseY);
                        const auto ids = stringra::editor::PickEntitiesInScreenRect(
                            *ctx.editorWorld, camera, aspect, x0, y0, x1, y1,
                            static_cast<float>(width_), static_cast<float>(height_), lookup);

                        if (!additive_) ctx.selection->Clear();
                        for (const auto id : ids) ctx.selection->Add(id);
                    } else if (pressOnImage_) {
                        const auto ray = stringra::editor::MakePickRay(
                            camera, aspect, mouseX, mouseY,
                            static_cast<float>(width_), static_cast<float>(height_));
                        const auto hit = stringra::editor::PickEntity(*ctx.editorWorld, ray, lookup);

                        if (hit.has_value()) {
                            if (additive_) ctx.selection->Toggle(hit->entity);
                            else           ctx.selection->Select(hit->entity);
                        } else if (!additive_) {
                            ctx.selection->Clear();
                        }
                    }
                }
                dragPending_  = false;
                dragActive_   = false;
                pressOnImage_ = false;
                additive_     = false;
            }

            // 拖拽中的框选矩形
            if (dragActive_) {
                const ImVec2 a(itemMin.x + dragStartX_, itemMin.y + dragStartY_);
                const ImVec2 b(itemMin.x + mouseX, itemMin.y + mouseY);
                ImDrawList* drawList = ImGui::GetForegroundDrawList();
                drawList->AddRectFilled(a, b, IM_COL32(255, 155, 40, 40));
                drawList->AddRect(a, b, IM_COL32(255, 155, 40, 220));
            }
        }

        DrawGizmoOverlay(ctx, itemMin.x, itemMin.y);

        // M7：物理调试线（世界空间线段 → 视口像素），仅在 Play 且有数据时绘制。
        if (!ctx.physicsDebugLines.empty() && ctx.camera != nullptr) {
            const auto camera = ctx.camera->BuildCamera();
            const float aspect = static_cast<float>(width_) / static_cast<float>(height_);
            ImDrawList* drawList = ImGui::GetWindowDrawList();
            for (const auto& line : ctx.physicsDebugLines) {
                const auto a = stringra::editor::ProjectToScreen(
                    camera, aspect, line.a, static_cast<float>(width_),
                    static_cast<float>(height_));
                const auto b = stringra::editor::ProjectToScreen(
                    camera, aspect, line.b, static_cast<float>(width_),
                    static_cast<float>(height_));
                if (!a || !b) continue;
                const ImU32 color = ImGui::ColorConvertFloat4ToU32(
                    ImVec4(line.color.x, line.color.y, line.color.z, 1.0f));
                drawList->AddLine(
                    ImVec2(itemMin.x + a->x, itemMin.y + a->y),
                    ImVec2(itemMin.x + b->x, itemMin.y + b->y), color, 1.5f);
            }
        }

        // ---- 视口工具条：Gizmo 模式/坐标系 + PIE ----
        ImGui::SetCursorPos(ImVec2(10.0f, 34.0f));
        ImGui::BeginGroup();
        const auto modeButton = [this](const char* label, stringra::editor::GizmoMode mode) {
            const bool active = gizmoMode_ == mode;
            if (active) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.30f, 0.55f, 0.85f, 1.0f));
            if (ImGui::SmallButton(label)) gizmoMode_ = mode;
            if (active) ImGui::PopStyleColor();
        };
        modeButton("T", stringra::editor::GizmoMode::Translate);
        ImGui::SameLine();
        modeButton("R", stringra::editor::GizmoMode::Rotate);
        ImGui::SameLine();
        modeButton("S", stringra::editor::GizmoMode::Scale);
        ImGui::SameLine();
        if (ImGui::SmallButton(gizmoSpace_ == stringra::editor::GizmoSpace::World ? "World" : "Local")) {
            gizmoSpace_ = gizmoSpace_ == stringra::editor::GizmoSpace::World
                ? stringra::editor::GizmoSpace::Local : stringra::editor::GizmoSpace::World;
        }
        ImGui::SameLine();
        if (ImGui::Checkbox("Phys", &ctx.showPhysicsDebug)) {
            if (ctx.setPhysicsDebugDraw) ctx.setPhysicsDebugDraw(ctx.showPhysicsDebug);
        }

        if (ctx.onPlay) {
            ImGui::SameLine();
            if (!ctx.playActive) {
                if (ImGui::SmallButton("Play")) ctx.onPlay();
            } else {
                if (ImGui::SmallButton(ctx.playPaused ? "Resume" : "Pause")) ctx.onPause();
                ImGui::SameLine();
                if (ImGui::SmallButton("Stop")) ctx.onStop();
            }
        }
        ImGui::EndGroup();
    } else {
        dragPending_ = dragActive_ = pressOnImage_ = false;
        ImGui::TextDisabled("Viewport unavailable");
    }

    // 左上角叠加信息
    if (ctx.camera != nullptr) {
        const glm::vec3 pos = ctx.camera->Position();
        ImGui::SetCursorPos(ImVec2(10.0f, 10.0f));
        ImGui::TextColored(ImVec4(1, 1, 1, 0.85f),
            "pos (%.2f, %.2f, %.2f)  yaw %.0f  pitch %.0f  RMB+WASD/QE  MMB pan  Alt+LMB orbit  F focus",
            pos.x, pos.y, pos.z, ctx.camera->YawDeg(), ctx.camera->PitchDeg());
    }

    ImGui::End();
}

// ===========================================================================
// Inspector（M5-3 可编辑）
// ===========================================================================

void InspectorPanel::OnDraw(stringra::editor::EditorContext& ctx) {
    if (!visible_) return;
    ImGui::Begin(GetName(), &visible_);

    if (ctx.editorWorld == nullptr || ctx.selection == nullptr || ctx.selection->IsEmpty()) {
        ImGui::TextDisabled("No entity selected");
        ImGui::End();
        return;
    }

    auto entity = ctx.editorWorld->FindByUUID(ctx.selection->Primary());
    if (!entity.IsValid()) {
        ImGui::TextDisabled("Selected entity no longer exists");
        ImGui::End();
        return;
    }

    if (ctx.selection->Size() > 1) {
        ImGui::Text("%zu entities selected", ctx.selection->Size());
        for (const auto id : ctx.selection->All()) {
            const auto item = ctx.editorWorld->FindByUUID(id);
            const bool primary = id == ctx.selection->Primary();
            ImGui::BulletText("%s%s", primary ? "[primary] " : "",
                              item.IsValid() ? item.GetName().c_str() : "(deleted)");
        }
        ImGui::Separator();
        ImGui::TextDisabled("多选：下方显示主选中实体");
    }

    ImGui::Text("%s", entity.GetName().c_str());
    ImGui::TextDisabled("uuid %s", stringra::ToHexId(entity.uuid).c_str());
    ImGui::Separator();

    bool edited = false;

    // PIE 运行中 Inspector 只读（AC-16）。
    const bool readOnly = ctx.playActive;
    if (readOnly) {
        ImGui::TextColored(ImVec4(1.0f, 0.75f, 0.3f, 1.0f),
                           "Play mode: Inspector is read-only");
    }
    ImGui::BeginDisabled(readOnly);
    const auto transformBefore = stringra::editor::CaptureTransform(*ctx.editorWorld, entity.uuid);

    if (auto* t = entity.Get<stringra::scene::TransformComponent>()) {
        if (ImGui::CollapsingHeader("Transform", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (ReadVec3("Position", t->position)) edited = true;
            if (ReadRotationEuler(t->rotation)) edited = true;
            if (ReadPositiveScale(t->scale)) edited = true;
        }
    }

    if (auto* mr = entity.Get<stringra::scene::MeshRendererComponent>()) {
        if (ImGui::CollapsingHeader("Mesh Renderer", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (MeshCombo(ctx, mr->meshUuid)) edited = true;
            if (AssetSlot(ctx, "Mesh (drop asset)", mr->meshUuid, stringra::AssetType::Mesh,
                          entity.GetName())) {
                edited = true;
            }
            if (MaterialCombo(ctx, mr->materialUuid)) edited = true;
            if (AssetSlot(ctx, "Material (drop asset)", mr->materialUuid,
                          stringra::AssetType::Material, entity.GetName())) {
                edited = true;
            }

            if (ctx.materialLookup) {
                if (auto* material = ctx.materialLookup(mr->materialUuid)) {
                    ImGui::SeparatorText("Material");
                    const glm::vec3 albedoBefore = material->albedo;
                    if (ReadColor("Albedo", material->albedo)) {
                        edited = true;
                        if (ctx.commands != nullptr) {
                            ctx.commands->PushExecuted(
                                ctx, std::make_unique<stringra::editor::MaterialAlbedoCommand>(
                                         mr->materialUuid, albedoBefore, material->albedo));
                        }
                    }
                    if (ImGui::SliderFloat("Metallic", &material->metallic, 0.0f, 1.0f)) {
                        edited = true;
                    }
                    if (ImGui::SliderFloat("Smoothness", &material->smoothness, 0.0f, 1.0f)) {
                        edited = true;
                    }

                    // 贴图槽：拖入 PNG 后立即加载并出现在视口（AC-14）。
                    stringra::AssetId textureAsset = material->albedoTextureAsset;
                    if (AssetSlot(ctx, "Albedo Texture", textureAsset,
                                  stringra::AssetType::Texture, entity.GetName())) {
                        material->albedoTextureAsset = textureAsset;
                        if (ctx.textureLookup) {
                            material->albedoTexture =
                                ctx.textureLookup(textureAsset, entity.GetName());
                        }
                        edited = true;
                    }
                }
            }
        }
    }

    if (auto* audio = entity.Get<stringra::scene::AudioSourceComponent>()) {
        if (ImGui::CollapsingHeader("Audio Source", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (AssetSlot(ctx, "Audio Clip", audio->clip, stringra::AssetType::AudioClip,
                          entity.GetName())) {
                edited = true;
            }
            if (ImGui::Checkbox("Play On Start", &audio->playOnStart)) edited = true;
            if (ImGui::Checkbox("Loop", &audio->loop)) edited = true;
            if (ImGui::SliderFloat("Volume", &audio->volume, 0.0f, 1.0f)) edited = true;
            if (ImGui::SliderFloat("Pitch", &audio->pitch, 0.1f, 4.0f)) edited = true;
            if (ImGui::Checkbox("Spatialized", &audio->spatialized)) edited = true;
            if (audio->spatialized) {
                if (ReadFloatMin("Min Distance", audio->minDistance, 0.0f, "%.2f")) edited = true;
                if (ReadFloatMin("Max Distance", audio->maxDistance, 0.1f, "%.2f")) edited = true;
            }

            const bool hasClip =
                audio->clip != stringra::kInvalidAssetId && ctx.playAudio != nullptr;
            ImGui::BeginDisabled(!hasClip);
            if (ImGui::Button("Play")) ctx.playAudio(audio->clip);
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::BeginDisabled(ctx.stopAudio == nullptr);
            if (ImGui::Button("Stop")) ctx.stopAudio();
            ImGui::EndDisabled();
            if (IsAssetMissing(ctx, audio->clip)) {
                ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.35f, 1.0f), "source file missing");
            }
        }
    } else if (entity.IsValid()) {
        if (ImGui::Button("Add Audio Source")) {
            entity.Add<stringra::scene::AudioSourceComponent>();
            edited = true;
        }
    }

    if (auto* listener = entity.Get<stringra::scene::AudioListenerComponent>()) {
        if (ImGui::CollapsingHeader("Audio Listener", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (ImGui::Checkbox("Enabled##listener", &listener->enabled)) edited = true;
        }
    } else if (entity.IsValid()) {
        if (ImGui::Button("Add Audio Listener")) {
            entity.Add<stringra::scene::AudioListenerComponent>();
            edited = true;
        }
    }

    // ---- M7 物理：Rigid Body + Collider ----
    if (auto* body = entity.Get<stringra::scene::RigidBodyComponent>()) {
        if (ImGui::CollapsingHeader("Rigid Body", ImGuiTreeNodeFlags_DefaultOpen)) {
            int motion = static_cast<int>(body->motion);
            const char* motions[] = {"Static", "Kinematic", "Dynamic"};
            if (ImGui::Combo("Motion", &motion, motions, IM_ARRAYSIZE(motions))) {
                body->motion = static_cast<stringra::scene::BodyMotionType>(motion);
                edited = true;
            }
            if (body->motion == stringra::scene::BodyMotionType::Dynamic) {
                if (ImGui::SliderFloat("Mass", &body->mass, 0.01f, 100.0f, "%.2f kg")) {
                    edited = true;
                }
            }
            if (ImGui::SliderFloat("Friction", &body->friction, 0.0f, 1.0f)) edited = true;
            if (ImGui::SliderFloat("Restitution", &body->restitution, 0.0f, 1.0f)) edited = true;
            if (ImGui::Checkbox("Use Gravity", &body->useGravity)) edited = true;
        }
    } else if (entity.IsValid()) {
        if (ImGui::Button("Add Rigid Body")) {
            entity.Add<stringra::scene::RigidBodyComponent>();
            edited = true;
        }
    }

    if (auto* collider = entity.Get<stringra::scene::ColliderComponent>()) {
        if (ImGui::CollapsingHeader("Collider", ImGuiTreeNodeFlags_DefaultOpen)) {
            int shape = static_cast<int>(collider->shape);
            const char* shapes[] = {"Box", "Sphere", "Capsule"};
            if (ImGui::Combo("Shape", &shape, shapes, IM_ARRAYSIZE(shapes))) {
                collider->shape = static_cast<stringra::scene::ColliderShape>(shape);
                edited = true;
            }
            switch (collider->shape) {
                case stringra::scene::ColliderShape::Box:
                    if (ReadVec3("Half Extents", collider->halfExtents)) edited = true;
                    break;
                case stringra::scene::ColliderShape::Sphere:
                    if (ReadFloatMin("Radius", collider->radius, 0.001f)) edited = true;
                    break;
                case stringra::scene::ColliderShape::Capsule:
                    if (ReadFloatMin("Radius", collider->radius, 0.001f)) edited = true;
                    if (ReadFloatMin("Height", collider->height, 0.001f)) edited = true;
                    break;
                default:
                    break;
            }
            if (ReadVec3("Offset", collider->offset)) edited = true;
            if (ImGui::Checkbox("Is Trigger", &collider->isTrigger)) edited = true;
        }
    } else if (entity.IsValid()) {
        if (ImGui::Button("Add Collider")) {
            entity.Add<stringra::scene::ColliderComponent>();
            edited = true;
        }
    }

    // ---- M7 逻辑模块 ----
    if (auto* logic = entity.Get<stringra::scene::LogicModuleComponent>()) {
        if (ImGui::CollapsingHeader("Logic Module", ImGuiTreeNodeFlags_DefaultOpen)) {
            char moduleName[128];
            std::snprintf(moduleName, sizeof(moduleName), "%s", logic->moduleName.c_str());
            if (ImGui::InputText("Module", moduleName, sizeof(moduleName))) {
                logic->moduleName = moduleName;
                edited = true;
            }

            char properties[1024];
            std::snprintf(properties, sizeof(properties), "%s", logic->propertiesJson.c_str());
            if (ImGui::InputTextMultiline("Properties (JSON)", properties, sizeof(properties),
                                          ImVec2(-1.0f, 80.0f))) {
                logic->propertiesJson = properties;
                edited = true;
            }
            if (ImGui::Checkbox("Enabled##logic", &logic->enabled)) edited = true;
            ImGui::TextDisabled("模块由 Play 时的运行时加载；Build & Reload 可热重载");
        }
    } else if (entity.IsValid()) {
        if (ImGui::Button("Add Logic Module")) {
            entity.Add<stringra::scene::LogicModuleComponent>();
            edited = true;
        }
    }

    if (auto* dl = entity.Get<stringra::scene::DirectionalLightComponent>()) {
        if (ImGui::CollapsingHeader("Directional Light", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (ReadPositiveDirection(dl->direction)) edited = true;
            if (ReadColor("Color", dl->color)) edited = true;
            if (ReadFloatMin("Intensity", dl->intensity, 0.0f)) edited = true;
        }
    }

    if (auto* pl = entity.Get<stringra::scene::PointLightComponent>()) {
        if (ImGui::CollapsingHeader("Point Light", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (ReadColor("Color", pl->color)) edited = true;
            if (ReadFloatMin("Intensity", pl->intensity, 0.0f)) edited = true;
            if (ReadFloatMin("Range", pl->range, 0.1f, "%.2f")) edited = true;
        }
    }

    if (auto* cam = entity.Get<stringra::scene::CameraComponent>()) {
        if (ImGui::CollapsingHeader("Camera", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (ImGui::Checkbox("Orthographic", &cam->orthographic)) edited = true;

            float fov = cam->fovYDeg;
            if (ImGui::InputFloat("FOV Y", &fov, 0.0f, 0.0f, "%.2f")) {
                if (std::isfinite(fov) && fov >= 1.0f && fov <= 179.0f) {
                    cam->fovYDeg = fov;
                    edited = true;
                } else {
                    STRINGRA_LOG_WARN("editor", "rejected FOV {} (allowed 1..179)", fov);
                }
            }

            float nearPlane = cam->nearPlane;
            if (ImGui::InputFloat("Near", &nearPlane, 0.0f, 0.0f, "%.3f")) {
                if (std::isfinite(nearPlane) && nearPlane > 0.0f) {
                    cam->nearPlane = nearPlane;
                    edited = true;
                } else {
                    STRINGRA_LOG_WARN("editor", "rejected near plane {} (must be > 0)", nearPlane);
                }
            }

            float farPlane = cam->farPlane;
            if (ImGui::InputFloat("Far", &farPlane, 0.0f, 0.0f, "%.1f")) {
                if (std::isfinite(farPlane) && farPlane > cam->nearPlane) {
                    cam->farPlane = farPlane;
                    edited = true;
                } else {
                    STRINGRA_LOG_WARN("editor", "rejected far plane {} (must be > near)",
                                farPlane);
                }
            }
        }
    }

    ImGui::EndDisabled();

    if (!readOnly && edited && ctx.commands != nullptr) {
        if (entity.Get<stringra::scene::TransformComponent>() != nullptr) {
            const auto transformAfter =
                stringra::editor::CaptureTransform(*ctx.editorWorld, entity.uuid);
            const bool changed =
                glm::length(transformAfter.position - transformBefore.position) > 1e-6f ||
                glm::length(transformAfter.scale - transformBefore.scale) > 1e-6f ||
                std::abs(glm::dot(transformAfter.rotation, transformBefore.rotation)) < 0.99999f;
            if (changed) {
                ctx.commands->PushExecuted(
                    ctx, std::make_unique<stringra::editor::TransformCommand>(
                             entity.uuid, transformBefore, transformAfter, "Edit Transform"));
            }
        }
    }

    if (edited) {
        ctx.sceneDirty = true;
        ctx.statusMessage = "Entity edited";
    }

    ImGui::End();
}

// ===========================================================================
// Console
// ===========================================================================

void ConsolePanel::OnDraw(stringra::editor::EditorContext& ctx) {
    if (!visible_) return;
    ImGui::Begin(GetName(), &visible_);

    if (ctx.console == nullptr) {
        ImGui::TextDisabled("Console sink unavailable");
        ImGui::End();
        return;
    }

    if (ImGui::Combo("Level", &levelFilter_, kLevelNames, IM_ARRAYSIZE(kLevelNames))) {
        ctx.console->SetLevelFilter(static_cast<stringra::LogLevel>(levelFilter_));
    }
    ImGui::SameLine();
    char category[64];
    std::snprintf(category, sizeof(category), "%s", categoryFilter_.c_str());
    ImGui::SetNextItemWidth(140.0f);
    if (ImGui::InputTextWithHint("##category", "category filter", category, sizeof(category))) {
        categoryFilter_ = category;
        ctx.console->SetCategoryFilter(categoryFilter_);
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(200.0f);
    {
        char search[128];
        std::snprintf(search, sizeof(search), "%s", search_.c_str());
        if (ImGui::InputTextWithHint("##search", "search...", search, sizeof(search))) {
            search_ = search;
        }
    }
    ImGui::SameLine();
    ImGui::Checkbox("Auto-scroll", &autoScroll_);
    ImGui::SameLine();
    if (ImGui::Button("Clear")) ctx.console->Clear();
    ImGui::SameLine();
    if (ImGui::Button("Copy")) {
        const auto entries = ctx.console->SnapshotFiltered();
        std::string text;
        for (const auto& e : entries) {
            text += fmt::format("[{}][{}] {}\n", LevelLabel(e.level), e.category, e.message);
        }
        ImGui::SetClipboardText(text.c_str());
    }

    ImGui::Separator();
    ImGui::BeginChild("##console_scroll", ImVec2(0, 0), ImGuiChildFlags_None,
                      ImGuiWindowFlags_HorizontalScrollbar);

    const auto entries = ctx.console->SnapshotFiltered();
    for (const auto& e : entries) {
        if (!search_.empty()) {
            const bool hit = e.message.find(search_) != std::string::npos ||
                             e.category.find(search_) != std::string::npos;
            if (!hit) continue;
        }
        ImGui::PushStyleColor(ImGuiCol_Text, LevelColor(e.level));
        ImGui::Text("[%s][%s] %s", LevelLabel(e.level), e.category.c_str(), e.message.c_str());
        ImGui::PopStyleColor();
    }

    if (autoScroll_ && ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 1.0f) {
        ImGui::SetScrollHereY(1.0f);
    }
    ImGui::EndChild();
    ImGui::End();
}

// ===========================================================================
// Stats
// ===========================================================================

void StatsPanel::OnDraw(stringra::editor::EditorContext& ctx) {
    if (!visible_) return;
    ImGui::Begin(GetName(), &visible_);

    ImGui::Text("FPS %.1f (P95 %.2f ms)", fps, frameTimeMs);
    ImGui::Separator();
    ImGui::Text("Draw Calls  %zu", drawCalls);
    ImGui::Text("Triangles   %zu", triangles);
    ImGui::Text("Entities    %zu", ctx.editorWorld ? ctx.editorWorld->EntityCount() : 0);
    if (ctx.playActive) {
        ImGui::SeparatorText("Runtime (PIE)");
        ImGui::Text("Physics bodies   %zu", ctx.runtimePhysicsBodies);
        ImGui::Text("Audio voices     %zu", ctx.runtimeAudioVoices);
        ImGui::Text("Logic instances  %zu", ctx.runtimeLogicInstances);
        ImGui::Text("Debug lines      %zu", ctx.physicsDebugLines.size());
    }
    ImGui::Text("Backend     %s", ctx.renderDevice ? ctx.renderDevice->GetBackendName().data() : "n/a");
    ImGui::Text("Project     %s", ctx.project ? ctx.project->Name().c_str() : "-");
    ImGui::Text("Scene       %s%s", ctx.scenePath.c_str(), ctx.sceneDirty ? " *" : "");
    if (ctx.camera != nullptr) {
        const glm::vec3 p = ctx.camera->Position();
        ImGui::Text("Camera      (%.2f, %.2f, %.2f)", p.x, p.y, p.z);
    }
    ImGui::End();
}

// ===========================================================================
// Asset Browser（M5-4：真实资源、网格/列表、拖放导入与拖到 Inspector）
// ===========================================================================

namespace {

constexpr const char* kAssetFilterNames[] = {"All", "Texture", "Mesh", "Material", "Audio"};

bool MatchesTypeFilter(stringra::AssetType type, int filter) {
    switch (filter) {
    case 1: return type == stringra::AssetType::Texture;
    case 2: return type == stringra::AssetType::Mesh;
    case 3: return type == stringra::AssetType::Material;
    case 4: return type == stringra::AssetType::AudioClip;
    default: return true;
    }
}

bool MatchesSearch(const stringra::AssetMeta& meta, const char* search) {
    if (search == nullptr || search[0] == '\0') return true;
    const std::string needle = ToLowerCopy(search);
    return ToLowerCopy(meta.sourcePath).find(needle) != std::string::npos;
}

const char* AssetTypeTag(stringra::AssetType type) {
    switch (type) {
    case stringra::AssetType::Texture:   return "TEX";
    case stringra::AssetType::Mesh:      return "MESH";
    case stringra::AssetType::Material:  return "MAT";
    case stringra::AssetType::AudioClip: return "AUD";
    default:                        return "?";
    }
}

} // namespace

void AssetBrowserPanel::OnDraw(stringra::editor::EditorContext& ctx) {
    if (!visible_) return;
    ImGui::Begin(GetName(), &visible_);

    // ---- 工具栏：视图切换 / 刷新 / 过滤 / 搜索 ----
    if (ImGui::Button(gridView_ ? "List" : "Grid")) gridView_ = !gridView_;
    ImGui::SameLine();
    if (ImGui::Button("Refresh")) {
        if (ctx.refreshAssets) ctx.refreshAssets();
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(130.0f);
    ImGui::Combo("##filter", &typeFilter_, kAssetFilterNames,
                 static_cast<int>(std::size(kAssetFilterNames)));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##asset_search", "search assets...",
                             searchBuffer_, sizeof(searchBuffer_));
    ImGui::Separator();

    if (ctx.assets == nullptr) {
        ImGui::TextDisabled("No asset database (open a project)");
        ImGui::End();
        return;
    }

    ImGui::TextDisabled("assets: %s", ctx.assets->AssetRootDirectory().c_str());
    if (!ctx.assets->Errors().empty()) {
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(1.0f, 0.7f, 0.3f, 1.0f), "(%zu scan errors)",
                           ctx.assets->Errors().size());
        if (ImGui::IsItemHovered()) {
            std::string tooltip;
            for (const std::string& error : ctx.assets->Errors()) tooltip += error + "\n";
            ImGui::SetTooltip("%s", tooltip.c_str());
        }
    }

    // ---- 内置网格（始终可拖到 Mesh 槽） ----
    if (ImGui::CollapsingHeader("Built-in Meshes##builtin")) {
        for (const auto& info : BuiltinMeshCatalog()) {
            ImGui::PushID(info.id);
            ImGui::BulletText("%s  (%s)", std::string(info.name).c_str(),
                              stringra::ToHexId(info.id).c_str());
            DrawAssetDragSource(ctx, info.id, stringra::AssetType::Mesh, info.name);
            ImGui::PopID();
        }
    }

    // ---- 项目资源 ----
    std::vector<const stringra::AssetMeta*> visible;
    visible.reserve(ctx.assets->All().size());
    for (const stringra::AssetMeta& meta : ctx.assets->All()) {
        if (!MatchesTypeFilter(meta.type, typeFilter_)) continue;
        if (!MatchesSearch(meta, searchBuffer_)) continue;
        visible.push_back(&meta);
    }

    if (visible.empty()) {
        ImGui::TextDisabled("No assets match. 把 PNG / glTF / OBJ / WAV / .sgrmat 拖到这里导入。");
    } else if (gridView_) {
        const float cellWidth = 124.0f;
        const float available = ImGui::GetContentRegionAvail().x;
        int columns = static_cast<int>(available / cellWidth);
        columns = std::max(columns, 1);

        ImGui::Columns(columns, nullptr, false);
        for (const stringra::AssetMeta* meta : visible) {
            ImGui::PushID(static_cast<int>(meta->id));
            const bool selected = meta->id == selected_;
            if (meta->missing) ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.4f, 0.35f, 1.0f));
            const std::string label = std::string(AssetTypeTag(meta->type)) + "\n" +
                                      GetFileName(meta->sourcePath) + "###asset";
            if (ImGui::Button(label.c_str(), ImVec2(-1.0f, 56.0f))) {
                selected_ = meta->id;
            }
            if (meta->missing) ImGui::PopStyleColor();
            if (selected) {
                ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(),
                                                     ImGui::GetItemRectMax(),
                                                     IM_COL32(80, 160, 255, 255));
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s%s\n%s", meta->sourcePath.c_str(),
                                  meta->missing ? "\n(source file missing)" : "",
                                  ToHexId(meta->id).c_str());
            }
            DrawAssetDragSource(ctx, meta->id, meta->type, meta->sourcePath);
            ImGui::NextColumn();
            ImGui::PopID();
        }
        ImGui::Columns(1);
    } else {
        constexpr ImGuiTableFlags kFlags =
            ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV |
            ImGuiTableFlags_ScrollY;
        if (ImGui::BeginTable("##asset_list", 4, kFlags)) {
            ImGui::TableSetupColumn("Type", ImGuiTableColumnFlags_WidthFixed, 52.0f);
            ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Path", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("Status", ImGuiTableColumnFlags_WidthFixed, 64.0f);
            ImGui::TableHeadersRow();

            for (const stringra::AssetMeta* meta : visible) {
                ImGui::PushID(static_cast<int>(meta->id));
                ImGui::TableNextRow();

                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(AssetTypeTag(meta->type));

                ImGui::TableSetColumnIndex(1);
                const bool selected = meta->id == selected_;
                if (meta->missing) {
                    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.4f, 0.35f, 1.0f));
                }
                if (ImGui::Selectable(GetFileName(meta->sourcePath).c_str(), selected,
                                      ImGuiSelectableFlags_SpanAllColumns)) {
                    selected_ = meta->id;
                }
                if (meta->missing) ImGui::PopStyleColor();
                DrawAssetDragSource(ctx, meta->id, meta->type, meta->sourcePath);

                ImGui::TableSetColumnIndex(2);
                ImGui::TextDisabled("%s", meta->sourcePath.c_str());

                ImGui::TableSetColumnIndex(3);
                if (meta->missing) {
                    ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.35f, 1.0f), "missing");
                } else {
                    ImGui::TextDisabled("ok");
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
    }

    // ---- 选中项详情 ----
    if (const stringra::AssetMeta* selected = ctx.assets->Find(selected_)) {
        ImGui::Separator();
        ImGui::Text("%s  [%s]", selected->sourcePath.c_str(), AssetTypeTag(selected->type));
        ImGui::TextDisabled("id %s  importer %s", ToHexId(selected->id).c_str(),
                            selected->importer.c_str());
        if (selected->missing) {
            ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.35f, 1.0f),
                               "源文件缺失：视口将显示洋红棋盘，Console 有 error");
        }
        if (selected->type == stringra::AssetType::AudioClip) {
            ImGui::BeginDisabled(ctx.playAudio == nullptr || selected->missing);
            if (ImGui::Button("Play")) ctx.playAudio(selected->id);
            ImGui::EndDisabled();
            ImGui::SameLine();
            ImGui::BeginDisabled(ctx.stopAudio == nullptr);
            if (ImGui::Button("Stop")) ctx.stopAudio();
            ImGui::EndDisabled();
        }
    }

    // ---- 外部文件拖入（OS → Asset Browser）----
    if (!ctx.pendingDroppedFiles.empty() &&
        ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows)) {
        if (ctx.importFiles) ctx.importFiles(ctx.pendingDroppedFiles);
        ctx.pendingDroppedFiles.clear();
    }

    ImGui::End();
}

// ===========================================================================
// Network 面板（M9）：状态 / RTT / 丢包 / 消息统计 / 延迟丢包模拟。
// ===========================================================================

void NetworkPanel::OnDraw(stringra::editor::EditorContext& ctx) {
    if (!visible_) return;
    ImGui::Begin(GetName(), &visible_);

#if !defined(STRINGRA_NET_AVAILABLE)
    ImGui::TextDisabled("Network disabled in this build (STRINGRA_ENABLE_NET=OFF)");
    ImGui::End();
    return;
#else
    if (ctx.network == nullptr) {
        ImGui::TextDisabled("Network runtime unavailable");
        ImGui::End();
        return;
    }

    using stringra::net::ClientConnectionState;
    using stringra::net::NetworkRole;

    const stringra::net::NetworkStatus status = ctx.network->Status();
    const char* roleText = "Offline";
    switch (status.role) {
    case NetworkRole::Server: roleText = "Server"; break;
    case NetworkRole::Client: roleText = "Client"; break;
    case NetworkRole::Offline: roleText = "Offline"; break;
    }
    const char* stateText = "Disconnected";
    switch (status.clientState) {
    case ClientConnectionState::Disconnected: stateText = "Disconnected"; break;
    case ClientConnectionState::Connecting:   stateText = "Connecting"; break;
    case ClientConnectionState::Handshaking:  stateText = "Handshaking"; break;
    case ClientConnectionState::Connected:    stateText = "Connected"; break;
    case ClientConnectionState::Failed:       stateText = "Failed"; break;
    }

    if (!simulationSync_) {
        latencyMs_ = static_cast<int>(status.simulation.latencyMs);
        lossPercent_ = status.simulation.packetLoss * 100.0f;
        simulationSync_ = true;
    }

    ImGui::Text("Role     %s", roleText);
    ImGui::Text("State    %s%s", stateText, status.listening ? " (listening)" : "");
    ImGui::Text("Endpoint %s:%u", status.address.c_str(),
                static_cast<unsigned>(status.port));
    ImGui::Text("Protocol v%u", status.protocolVersion);
    ImGui::Separator();

    ImGui::Text("RTT       %u ms", status.rttMs);
    ImGui::Text("Packet loss %.1f %%", static_cast<double>(status.packetLossPercent));
    ImGui::Text("Messages  out %llu / in %llu",
                static_cast<unsigned long long>(status.messagesSent),
                static_cast<unsigned long long>(status.messagesReceived));
    ImGui::Text("Bytes     out %llu / in %llu",
                static_cast<unsigned long long>(status.bytesSent),
                static_cast<unsigned long long>(status.bytesReceived));
    ImGui::Text("Snapshots out %llu / in %llu",
                static_cast<unsigned long long>(status.snapshotsSent),
                static_cast<unsigned long long>(status.snapshotsReceived));
    ImGui::Text("Simulated drops %llu",
                static_cast<unsigned long long>(status.simulatedDrops));
    if (status.role == NetworkRole::Server) {
        ImGui::Text("Clients   %u", status.clientCount);
    }
    if (status.role == NetworkRole::Client) {
        ImGui::Text("Reconnects %llu",
                    static_cast<unsigned long long>(status.reconnectCount));
    }
    if (!status.lastError.empty()) {
        ImGui::TextWrapped("Last error: %s", status.lastError.c_str());
    }

    ImGui::SeparatorText("Connection");
    ImGui::InputText("Address", address_, sizeof(address_));
    ImGui::InputInt("Port", &port_);
    if (port_ < 1) port_ = 1;
    if (port_ > 65535) port_ = 65535;

    const bool offline = status.role == NetworkRole::Offline;
    ImGui::BeginDisabled(!offline);
    if (ImGui::Button("Host (Server)")) {
        if (ctx.netHost != nullptr) {
            ctx.netHost(std::string(address_), static_cast<std::uint16_t>(port_));
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Join (Client)")) {
        if (ctx.netJoin != nullptr) {
            ctx.netJoin(std::string(address_), static_cast<std::uint16_t>(port_));
        }
    }
    ImGui::EndDisabled();

    if (!offline) {
        ImGui::SameLine();
        ImGui::BeginDisabled(!ctx.netStop);
        if (ImGui::Button("Disconnect")) {
            if (ctx.netStop != nullptr) ctx.netStop();
        }
        ImGui::EndDisabled();
    }
    if (!ctx.playActive) {
        ImGui::TextDisabled("Host/Join 需要先 Play（运行时世界作为复制目标）");
    }

    ImGui::SeparatorText("Simulation");
    ImGui::InputInt("Latency (ms)", &latencyMs_);
    if (latencyMs_ < 0) latencyMs_ = 0;
    ImGui::SliderFloat("Packet loss", &lossPercent_, 0.0f, 20.0f, "%.1f %%");
    if (ImGui::Button("Apply simulation")) {
        stringra::net::NetSimulation simulation;
        simulation.latencyMs = static_cast<std::uint32_t>(latencyMs_);
        simulation.packetLoss = std::clamp(lossPercent_ / 100.0f, 0.0f, 1.0f);
        ctx.network->SetSimulation(simulation);
        simulationSync_ = false;
    }

    if (status.role == NetworkRole::Server) {
        ImGui::SeparatorText("Connected clients");
        const std::vector<stringra::net::NetworkClientInfo> clients = ctx.network->Clients();
        if (clients.empty()) {
            ImGui::TextDisabled("none");
        } else {
            for (const auto& client : clients) {
                ImGui::Text("peer %u  RTT %u ms  loss %.1f %%  out/in %llu/%llu",
                            client.peer, client.rttMs,
                            static_cast<double>(client.packetLossPercent),
                            static_cast<unsigned long long>(client.messagesSent),
                            static_cast<unsigned long long>(client.messagesReceived));
            }
        }
    }

    ImGui::End();
#endif
}

} // namespace stringra::editor
