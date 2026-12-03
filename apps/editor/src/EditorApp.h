#pragma once

#include "stringra/core/Log.h"
#include "stringra/core/Types.h"
#include "stringra/editor_core/CommandStack.h"
#include "stringra/editor_core/EditorContext.h"
#include "stringra/editor_core/GpuResourceCache.h"
#include "stringra/editor_core/PieController.h"
#include "stringra/platform/Platform.h"
#include "stringra/render/Material.h"
#include "stringra/render/Mesh.h"
#include "stringra/render/RenderTypes.h"
#include "stringra/render/SceneRenderer.h"
#include "stringra/scene/World.h"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace stringra {
class AssetDatabase;
}

namespace stringra::audio {
class AudioSystem;
}

namespace stringra::render {
class IRenderDevice;
}

namespace stringra::net {
class NetworkRuntime;
}

namespace stringra::editor {

class HierarchyPanel;
class ViewportPanel;

class IEditorPanel {
public:
    virtual ~IEditorPanel() = default;
    virtual const char* GetName() const = 0;
    virtual bool&       Visibility() = 0;
    // ImGui 帧之前的场景渲染（仅 Viewport 使用）
    virtual void OnRender(stringra::editor::EditorContext& /*ctx*/) {}
    // ImGui 帧内绘制
    virtual void OnDraw(stringra::editor::EditorContext& ctx) = 0;
};

struct EditorOptions {
    std::string projectPath;   // .sgrproject.json；空 = 未指定
    std::string scenePath;     // 可选覆盖（相对项目根或绝对）
    int         maxFrames = 0; // >0 时自动退出（CI 冒烟）
    stringra::LogLevel logLevel = stringra::LogLevel::Info;
    bool        enableDebugLayer = true;
    bool        preferWarp = false;
    bool        portable = false;  // --portable：配置/日志/布局写到 exe 目录
};

class EditorApp {
public:
    explicit EditorApp(EditorOptions options);
    ~EditorApp();

    int Run();

    // 供面板回调
    void NewScene();
    void BuildSampleScene();
    void OpenProject(std::string_view path);
    void RefreshRecentProjects();
    void RefreshAssets();
    void ImportAssets(const std::vector<std::string>& files);
    void SaveScene();
    void SaveSceneAs(std::string_view path);
    void LoadDefaultScene();
    void RequestResetLayout() { resetLayoutRequested_ = true; }

    // M6：场景/未保存/PIE/快捷键
    void OpenScene(std::string_view path);
    void RequestNewScene();
    void RequestOpenScene();
    void RequestOpenProject(std::string_view path = {});
    void RequestExit();
    void RequestSaveAs();
    void PlayInEditor();
    void PausePlay();
    void StopPlay();
    // M7：构建 sample_game_module 并在运行中热重载（失败保留旧库）。
    void BuildAndReloadModule();
    [[nodiscard]] bool IsPlayActive() const { return pie_.IsActive(); }
    [[nodiscard]] bool IsDirty() const { return ctx_.sceneDirty; }

private:
    enum class PendingAction { None, NewScene, OpenScene, OpenProject, Exit };

    bool Initialize();
    void Shutdown();

    void BuildDefaultLayout(unsigned dockspaceId);
    void UpdateCameraInput(float dt);
    void DrawDockspace();
    void ProcessShortcuts();
    void DrawEditorModals();
    void ExecutePendingAction();
    void PromptUnsaved(PendingAction action);
    void DeleteSelected();
    void DuplicateSelected();
    void RequestRenameSelected();
    bool SaveCurrentScene();
    // M8：把当前帧统计写入日志（View → Write Stats / Ctrl+Shift+F）。
    void WriteStats();
    // 逻辑模块目录（<projectRoot>/Library/Modules）；无项目时为空。
    [[nodiscard]] std::string ModuleDirectory() const;
    // 音频预览用的独立 AudioSystem（不参与 PIE 世界）。
    bool EnsurePreviewAudio();

    EditorOptions options_;

    std::unique_ptr<stringra::IPlatform> platform_;
    stringra::IWindow*                   window_ = nullptr;
    std::unique_ptr<stringra::render::IRenderDevice> device_;

    stringra::scene::World         world_;
    std::unique_ptr<stringra::AssetDatabase> assetDb_;
    GpuResourceCache         resources_;
    stringra::editor::Selection    selection_;
    stringra::editor::EditorCameraController camera_;
    stringra::editor::Project      project_;
    bool                     hasProject_ = false;
    std::vector<std::string> recentProjects_;

    std::shared_ptr<stringra::editor::ConsoleLogSink> consoleSink_;

    stringra::editor::EditorContext ctx_;

    // M6：命令栈 / PIE 状态机
    stringra::editor::CommandStack  commandStack_;
    stringra::editor::PieController pie_;

    // M7：音频预览（独立于 PIE 运行时音频）。
#if defined(STRINGRA_AUDIO_AVAILABLE)
    std::unique_ptr<stringra::audio::AudioSystem> previewAudio_;
#endif

    // M9：网络运行时（Network 面板控制；PIE 运行时世界作为复制目标）。
#if defined(STRINGRA_NET_AVAILABLE)
    std::unique_ptr<stringra::net::NetworkRuntime> network_;
#endif

    // M8：最近一帧的统计快照（Write Stats 用）。
    float lastFps_ = 0.0f;
    float lastFrameP95Ms_ = 0.0f;

    HierarchyPanel* hierarchyPanel_ = nullptr;
    ViewportPanel*  viewportPanel_  = nullptr;

    std::vector<std::unique_ptr<IEditorPanel>> panels_;

    std::uint64_t layoutDockspaceId_ = 0;
    bool          resetLayoutRequested_ = false;
    bool          viewportFocused_ = false;
    bool          quitRequested_ = false;
    std::string   sceneAbsolutePath_;   // 当前场景的绝对路径（保存用）

    // 打开项目对话框状态
    bool        openProjectPopup_ = false;
    std::string openProjectPathBuffer_;

    // M6 未保存提示 / 打开场景 / 另存为
    PendingAction pendingAction_ = PendingAction::None;
    std::string   pendingPath_;
    bool          openScenePopup_ = false;
    std::string   openScenePathBuffer_;
    bool          saveAsPopup_ = false;
    std::string   saveAsPathBuffer_;
    bool          unsavedPopupRequested_ = false;

    // 全局 F2 重命名
    bool          renamePopup_ = false;
    stringra::EntityId  renameTarget_ = stringra::kInvalidEntityId;
    std::string   renameBuffer_;
};

// 场景 → SceneRenderer：遍历世界，产出 draw call 并提交。
// 返回本次提交的统计（draw call / 三角面），供 Stats 面板与 Write Stats 使用。
stringra::render::SceneRenderer::Stats RenderWorldToCurrentTarget(
    stringra::editor::EditorContext& ctx, GpuResourceCache& cache, float aspect);

// 计算实体世界矩阵（沿父链拼接）。
[[nodiscard]] glm::mat4 ComputeWorldMatrix(stringra::scene::World& world,
                                           const stringra::scene::Entity& entity);

} // namespace stringra::editor
