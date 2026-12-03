#pragma once

#include "stringra/scene/World.h"

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#if defined(STRINGRA_PHYSICS_AVAILABLE)
#include "stringra/physics/PhysicsSystem.h"
#endif

namespace stringra::audio {
class AudioSystem;
}
namespace stringra::logic {
class LogicSystem;
}
namespace stringra::net {
class NetworkRuntime;
}

namespace stringra::editor {

enum class PlayState { Stopped, Playing, Paused };

// PIE 启动参数：音频剪辑解析、逻辑模块目录与调试选项。
struct PieOptions {
    std::function<std::string(stringra::AssetId)> resolveClip;
    std::string moduleDirectory;
    bool        nullAudio = true;   // 单测/CI 默认无声卡；编辑器显式设为 false
    bool        physicsDebug = false;
    // M9：运行中世界的网络运行时（可空）。逻辑模块通过宿主 API 收发消息。
    stringra::net::NetworkRuntime* network = nullptr;
};

// Play-in-Editor 状态机（文档 02 §10.5）。
// 编辑世界只读：入场时拍 JSON 快照并新建运行时世界，停止时销毁运行时世界。
// M7：运行时世界内挂接物理/音频/逻辑系统，Pause 暂停推进与音频。
class PieController {
public:
    PieController();
    ~PieController();

    PieController(const PieController&) = delete;
    PieController& operator=(const PieController&) = delete;

    // 从编辑世界快照启动。场景没有相机时失败（error 非空）。
    bool Start(stringra::scene::World& editorWorld, std::string* error = nullptr);
    bool Start(stringra::scene::World& editorWorld, const PieOptions& options,
               std::string* error = nullptr);

    void Pause();
    void Resume();
    void Stop();

    // 每帧调用；仅 Playing 状态推进系统。
    void Tick(float deltaSeconds);

    [[nodiscard]] PlayState State() const { return state_; }
    [[nodiscard]] bool IsActive() const { return state_ != PlayState::Stopped; }
    [[nodiscard]] bool IsPaused() const { return state_ == PlayState::Paused; }

    // 运行中返回运行时世界；停止后返回 nullptr。
    [[nodiscard]] stringra::scene::World* RuntimeWorld() { return runtimeWorld_.get(); }
    [[nodiscard]] const stringra::scene::World* RuntimeWorld() const { return runtimeWorld_.get(); }

    // 启动时的编辑态 JSON 快照（用于一致性校验/测试）。
    [[nodiscard]] const std::string& SnapshotJson() const { return snapshotJson_; }

    [[nodiscard]] std::size_t PhysicsBodyCount() const;
    [[nodiscard]] std::size_t AudioActiveVoiceCount() const;
    [[nodiscard]] std::size_t LogicInstanceCount() const;
    [[nodiscard]] int PhysicsStepCount() const;

    // 热重载运行中的逻辑模块；失败时保留旧库（文档 02 §13.3）。
    // path 为空时按 PieOptions::moduleDirectory 解析平台文件名。
    bool ReloadLogicModule(std::string_view moduleName, std::string_view path = {},
                           std::string* error = nullptr);

    void SetPhysicsDebugDraw(bool enabled);
    [[nodiscard]] bool IsPhysicsDebugDrawEnabled() const;

#if defined(STRINGRA_PHYSICS_AVAILABLE)
    // 世界空间物理调试线（由 Viewport 投影绘制）。
    [[nodiscard]] std::vector<stringra::physics::LineVertex> DebugLines() const;
#endif

private:
    PlayState state_ = PlayState::Stopped;
    std::string snapshotJson_;
    std::unique_ptr<stringra::scene::World> runtimeWorld_;

#if defined(STRINGRA_PHYSICS_AVAILABLE)
    std::unique_ptr<stringra::physics::PhysicsSystem> physics_;
#endif
#if defined(STRINGRA_AUDIO_AVAILABLE)
    std::unique_ptr<stringra::audio::AudioSystem> audio_;
#endif
#if defined(STRINGRA_LOGIC_AVAILABLE)
    std::unique_ptr<stringra::logic::LogicSystem> logic_;
#endif
    bool physicsDebug_ = false;
};

} // namespace stringra::editor
