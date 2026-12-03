#pragma once

#include "EditorApp.h"

#include "stringra/core/Log.h"
#include "stringra/editor_core/BuiltinAssets.h"
#include "stringra/editor_core/ConsoleLogSink.h"
#include "stringra/editor_core/EditorCommands.h"
#include "stringra/editor_core/Gizmo.h"

#include <functional>
#include <string>
#include <vector>

namespace stringra::editor {

class MenuBarPanel final : public IEditorPanel {
public:
    const char* GetName() const override { return "MenuBar"; }
    bool&       Visibility() override { return visible_; }
    void        OnDraw(stringra::editor::EditorContext& ctx) override;

    std::function<void()> onNewScene;
    std::function<void()> onLoadScene;
    std::function<void()> onSaveScene;
    std::function<void()> onSaveSceneAs;
    std::function<void()> onOpenProject;
    std::function<void(const std::string&)> onOpenRecentProject;
    std::function<void()> onResetLayout;
    std::function<void()> onExit;
    std::function<void()> onPlay;
    std::function<void()> onPause;
    std::function<void()> onStop;
    std::function<void()> onBuildAndReloadModule;
    std::function<void()> onWriteStats;

    // 最近项目路径（由 EditorApp 维护，指向其成员，菜单每帧直接读取）
    const std::vector<std::string>* recentProjects = nullptr;

    // 其他面板可见性（View 菜单控制）
    std::vector<std::pair<const char*, bool*>> panelToggles;

private:
    bool visible_ = true;
};

class HierarchyPanel final : public IEditorPanel {
public:
    const char* GetName() const override { return "Hierarchy"; }
    bool&       Visibility() override { return visible_; }
    void        OnDraw(stringra::editor::EditorContext& ctx) override;

    // 全局 Ctrl+D 调用；对当前选中执行 Duplicate（保持可见性无关）。
    void DuplicateSelected(stringra::editor::EditorContext& ctx);

private:
    void DrawEntityNode(stringra::editor::EditorContext& ctx, const stringra::scene::Entity& entity);
    void DrawSearchResults(stringra::editor::EditorContext& ctx);
    void DrawEntityContextMenu(stringra::editor::EditorContext& ctx,
                               const stringra::scene::Entity& entity, const std::string& label);
    void DrawEntityDragDrop(stringra::editor::EditorContext& ctx,
                            const stringra::scene::Entity& entity, const std::string& label);
    void DrawCreateMenu(stringra::editor::EditorContext& ctx, stringra::scene::Entity parent);
    void CreateEntity(stringra::editor::EditorContext& ctx, std::string_view name,
                      stringra::EntityId meshId, bool camera, bool dirLight, bool pointLight,
                      stringra::EntityId parent = stringra::kInvalidEntityId,
                      bool audioSource = false);

    // M5-2：换父时保持世界变换（newLocal = inverse(newParentWorld) * oldWorld）。
    void ReparentPreservingWorld(stringra::editor::EditorContext& ctx,
                                 const stringra::scene::Entity& child,
                                 const stringra::scene::Entity& newParent);
    // 深拷贝子树；newParent 为空则作为根。返回克隆的根实体。
    stringra::scene::Entity CopySubtree(stringra::editor::EditorContext& ctx,
                                  const stringra::scene::Entity& source,
                                  const stringra::scene::Entity& newParent);
    stringra::scene::Entity DuplicateEntity(stringra::editor::EditorContext& ctx,
                                      const stringra::scene::Entity& source);
    // node 是否在 root 的子树内（含 root 自身），用于拖拽循环检测。
    [[nodiscard]] bool IsInSubtree(const stringra::scene::Entity& node,
                                   const stringra::scene::Entity& root) const;

    stringra::scene::Entity renaming_;
    std::string       renameBuffer_;
    bool              openRename_ = false;
    char              searchBuffer_[128] = {};
    bool visible_ = true;
};

class ViewportPanel final : public IEditorPanel {
public:
    const char* GetName() const override { return "Viewport"; }
    bool&       Visibility() override { return visible_; }

    void SetResources(GpuResourceCache* resources) { resources_ = resources; }
    void OnRender(stringra::editor::EditorContext& ctx) override;
    void OnDraw(stringra::editor::EditorContext& ctx) override;

    [[nodiscard]] bool IsHovered() const { return hovered_; }

private:
    void EnsureTarget(stringra::render::IRenderDevice& device, int width, int height);
    void ReleaseTarget(stringra::render::IRenderDevice& device);

    GpuResourceCache* resources_ = nullptr;

    stringra::render::TextureHandle      colorTexture_ = stringra::render::kInvalidTexture;
    stringra::render::TextureHandle      depthTexture_ = stringra::render::kInvalidTexture;
    stringra::render::RenderTargetHandle renderTarget_ = stringra::render::kInvalidRenderTarget;

    int  width_ = 0;
    int  height_ = 0;
    bool hovered_ = false;
    bool visible_ = true;

    // M5-1 选择交互（屏幕坐标相对视口左上角）
    bool   pressOnImage_ = false;
    bool   dragPending_  = false;
    bool   dragActive_   = false;
    bool   additive_     = false;
    float  dragStartX_   = 0.0f;
    float  dragStartY_   = 0.0f;

    // M6-4 Gizmo（屏幕坐标相对视口左上角）
    stringra::editor::GizmoMode  gizmoMode_  = stringra::editor::GizmoMode::Translate;
    stringra::editor::GizmoSpace gizmoSpace_ = stringra::editor::GizmoSpace::World;

    bool                      gizmoDragging_ = false;
    stringra::editor::GizmoAxis     gizmoAxis_     = stringra::editor::GizmoAxis::None;
    stringra::EntityId              gizmoEntity_   = stringra::kInvalidEntityId;
    stringra::editor::TransformState gizmoBefore_{};
    stringra::editor::GizmoLayout   gizmoStartLayout_{};
    glm::vec2                 gizmoStartMouse_{0.0f};
    glm::vec2                 gizmoOriginScreen_{0.0f};
    glm::vec2                 gizmoAxisEndScreen_{0.0f};

    // 返回 true 表示本帧鼠标已被 Gizmo 消费（不应再做选择/框选）。
    bool HandleGizmo(stringra::editor::EditorContext& ctx, float itemMinX, float itemMinY,
                     float mouseX, float mouseY, bool imageHovered,
                     bool overToolbar);
    void DrawGizmoOverlay(stringra::editor::EditorContext& ctx,
                          float itemMinX, float itemMinY);
};

class InspectorPanel final : public IEditorPanel {
public:
    const char* GetName() const override { return "Inspector"; }
    bool&       Visibility() override { return visible_; }
    void        OnDraw(stringra::editor::EditorContext& ctx) override;

private:
    bool visible_ = true;
};

class ConsolePanel final : public IEditorPanel {
public:
    const char* GetName() const override { return "Console"; }
    bool&       Visibility() override { return visible_; }
    void        OnDraw(stringra::editor::EditorContext& ctx) override;

private:
    bool        visible_    = true;
    bool        autoScroll_ = true;
    std::string search_;
    int         levelFilter_ = 0;   // index into kLevelNames
    std::string categoryFilter_;
};

class StatsPanel final : public IEditorPanel {
public:
    const char* GetName() const override { return "Stats"; }
    bool&       Visibility() override { return visible_; }
    void        OnDraw(stringra::editor::EditorContext& ctx) override;

    float frameTimeMs = 0.0f;
    float fps = 0.0f;
    std::size_t drawCalls = 0;
    std::size_t triangles = 0;

private:
    bool visible_ = true;
};

class NetworkPanel final : public IEditorPanel {
public:
    const char* GetName() const override { return "Network"; }
    bool&       Visibility() override { return visible_; }
    void        OnDraw(stringra::editor::EditorContext& ctx) override;

private:
    bool  visible_ = true;
    char  address_[64] = "127.0.0.1";
    int   port_ = 7777;
    int   latencyMs_ = 0;
    float lossPercent_ = 0.0f;
    bool  simulationSync_ = false;
};

class AssetBrowserPanel final : public IEditorPanel {
public:
    const char* GetName() const override { return "Asset Browser"; }
    bool&       Visibility() override { return visible_; }
    void        OnDraw(stringra::editor::EditorContext& ctx) override;

private:
    bool        visible_  = true;
    bool        gridView_ = true;
    int         typeFilter_ = 0;  // 0=All, 1=Texture, 2=Mesh, 3=Material, 4=Audio
    char        searchBuffer_[128] = {};
    stringra::AssetId selected_ = 0;
};

} // namespace stringra::editor
