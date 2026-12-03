#pragma once

#include "stringra/core/Types.h"
#include "stringra/editor_core/ConsoleLogSink.h"
#include "stringra/editor_core/EditorCameraController.h"
#include "stringra/editor_core/Project.h"
#include "stringra/editor_core/Selection.h"
#include "stringra/render/Material.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <cstddef>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace stringra {
class AssetDatabase;
}

namespace stringra::render {
class IRenderDevice;
}

namespace stringra::scene {
class World;
}

namespace stringra::net {
class NetworkRuntime;
}

namespace stringra::editor {

class CommandStack;

// 面板共享状态。全部指针为非持有：生命周期由 EditorApp 控制。
// 不依赖 ImGui / stringra_platform（文档 16.1 的依赖约束）。
struct EditorContext {
    stringra::scene::World*        editorWorld   = nullptr;
    stringra::render::IRenderDevice* renderDevice = nullptr;

    Selection*              selection = nullptr;
    EditorCameraController* camera    = nullptr;
    Project*                project   = nullptr;
    ConsoleLogSink*         console   = nullptr;

    // 资源数据库（非持有）。未打开项目时仍可指向 cwd 下的 assets/。
    stringra::AssetDatabase* assets = nullptr;

    // M6 命令栈（非持有）。为空时面板退化为直接编辑（仅限测试）。
    CommandStack* commands = nullptr;

    // PIE 运行中：Inspector 只读、Hierarchy 禁止结构变更、Gizmo 隐藏。
    bool playActive = false;
    bool playPaused = false;

    // PIE 运行时的渲染世界（非持有）；为空时渲染 editorWorld。
    stringra::scene::World* renderWorld = nullptr;

    // PIE 控制（由 EditorApp 接线；未接线时菜单/按钮不显示）。
    std::function<void()> onPlay;
    std::function<void()> onPause;
    std::function<void()> onStop;

    // 全局 F2 重命名请求：Hierarchy 面板消费后清零。
    stringra::EntityId renameRequest = stringra::kInvalidEntityId;

    // Inspector 编辑材质参数用；返回缓存中的材质（不持有）。未接线时为空。
    std::function<stringra::render::Material*(stringra::AssetId)> materialLookup;

    // 把纹理资产加载到 GPU；sourceEntity 用于 AC-15 缺失资源报错。
    std::function<stringra::render::TextureHandle(stringra::AssetId, std::string_view)> textureLookup;
    std::function<void()> refreshAssets;
    std::function<void(const std::vector<std::string>&)> importFiles;

    // 音频预览（M7 使用 stringra_audio；未接线时降级为系统提示音）。
    std::function<void(stringra::AssetId)> playAudio;
    std::function<void()> stopAudio;

    // M7 运行时统计与物理调试绘制。
    struct DebugLine {
        glm::vec3 a{0.0f};
        glm::vec3 b{0.0f};
        glm::vec3 color{1.0f};
    };
    bool showPhysicsDebug = false;
    std::function<void(bool)> setPhysicsDebugDraw;
    std::vector<DebugLine> physicsDebugLines;
    std::size_t runtimePhysicsBodies = 0;
    std::size_t runtimeAudioVoices = 0;
    std::size_t runtimeLogicInstances = 0;

    // M8 渲染统计（上一帧视口场景，AC-25 性能基线）。
    std::size_t renderDrawCalls = 0;
    std::size_t renderTriangles = 0;

    // M9 网络（Network 面板消费；未启用网络时为空）。
    stringra::net::NetworkRuntime* network = nullptr;
    std::function<bool(const std::string&, std::uint16_t)> netHost;
    std::function<bool(const std::string&, std::uint16_t)> netJoin;
    std::function<void()> netStop;

    // 平台层本帧收到的文件拖放；Asset Browser 悬停时消费，未消费则帧尾丢弃。
    std::vector<std::string> pendingDroppedFiles;

    // 当前场景相对路径（相对项目根）；空 = 未命名。
    std::string  scenePath;
    bool         sceneDirty = false;
    std::string  statusMessage;

    // 每帧重置：Viewport 请求获得键盘焦点
    bool requestViewportFocus = false;

    // 结构变化（增删实体/组件）后自增，供面板做缓存失效。
    std::uint64_t sceneVersion = 0;

    [[nodiscard]] bool HasProject() const { return project != nullptr; }

};

} // namespace stringra::editor
