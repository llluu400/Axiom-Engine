#pragma once

#include "stringra/core/Result.h"
#include "stringra/core/Types.h"
#include "stringra/logic/ModuleApi.h"
#include "stringra/scene/World.h"

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace stringra::logic {

class ModuleHost;

// 逻辑模块运行时（文档 02 §13.2）。每个 LogicModuleComponent 创建一个实例；
// 宿主通过 StringraHostApi 暴露受控的引擎服务。
class LogicSystem {
public:
    using PlayAudioFn = std::function<Result<void>(stringra::EntityId)>;
    using StopAudioFn = std::function<void(stringra::EntityId)>;
    using KeyDownFn = std::function<bool(int)>;

    // M9：网络宿主回调（由 PieController/Player 接到 NetworkRuntime）。
    using NetSendFn =
        std::function<int(std::uint64_t, std::uint16_t, const void*, std::uint32_t)>;
    using NetReceiveFn =
        std::function<std::uint32_t(std::uint64_t, std::uint16_t*, void*, std::uint32_t)>;
    using NetStatusFn = std::function<bool()>;

    explicit LogicSystem(stringra::scene::World& world, std::string moduleDirectory = {});
    ~LogicSystem();

    LogicSystem(const LogicSystem&) = delete;
    LogicSystem& operator=(const LogicSystem&) = delete;

    // path 为空时按 moduleDirectory + 平台文件名约定解析。
    Result<void> LoadModule(const std::string& moduleName, const std::string& path = {});
    // 失败时保留旧模块（不破坏已加载状态），返回错误供 Console 显示。
    Result<void> ReloadModule(const std::string& moduleName, const std::string& path = {});
    void RemoveModule(const std::string& moduleName);

    [[nodiscard]] bool HasModule(std::string_view moduleName) const;
    [[nodiscard]] std::size_t ModuleCount() const { return modules_.size(); }
    [[nodiscard]] std::size_t InstanceCount() const { return instances_.size(); }

    // 按当前世界中的 LogicModuleComponent 建实例；已存在的实体跳过。
    Result<void> CreateInstances();
    void Update(float deltaSeconds);
    void DestroyInstances();

    void SetKeyDownCallback(KeyDownFn callback) { keyDown_ = std::move(callback); }
    void SetAudioCallbacks(PlayAudioFn play, StopAudioFn stop);
    void SetNetworkCallbacks(NetSendFn send, NetReceiveFn receive,
                             NetStatusFn connected, NetStatusFn isServer);

    [[nodiscard]] const std::string& ModuleDirectory() const { return moduleDirectory_; }
    void SetModuleDirectory(std::string directory) { moduleDirectory_ = std::move(directory); }

private:
    struct Instance {
        void*       handle = nullptr;
        std::string moduleName;
        stringra::EntityId entity = stringra::kInvalidEntityId;
    };

    std::string ResolveModulePath(const std::string& moduleName) const;

    static void HostLog(void* user, int level, const char* message);
    static int HostGetTransform(void* user, std::uint64_t entity, StringraTransform* out);
    static int HostSetTransform(void* user, std::uint64_t entity, const StringraTransform* in);
    static int HostIsKeyDown(void* user, int key);
    static int HostPlayAudio(void* user, std::uint64_t entity);
    static void HostStopAudio(void* user, std::uint64_t entity);
    static std::uint64_t HostSpawnEntity(void* user, const char* name);
    static int HostDestroyEntity(void* user, std::uint64_t entity);
    static float HostGetDeltaTime(void* user);
    static int HostNetSend(void* user, std::uint64_t entity, std::uint16_t messageId,
                           const void* data, std::uint32_t size);
    static std::uint32_t HostNetReceive(void* user, std::uint64_t entity,
                                        std::uint16_t* outMessageId, void* buffer,
                                        std::uint32_t capacity);
    static int HostNetIsConnected(void* user);
    static int HostNetIsServer(void* user);

    void BuildHostApi();

    stringra::scene::World* world_ = nullptr;
    std::string       moduleDirectory_;
    StringraHostApi         hostApi_{};
    float             lastDelta_ = 0.0f;
    KeyDownFn         keyDown_;
    PlayAudioFn       playAudio_;
    StopAudioFn       stopAudio_;
    NetSendFn         netSend_;
    NetReceiveFn      netReceive_;
    NetStatusFn       netConnected_;
    NetStatusFn       netIsServer_;

    std::unordered_map<std::string, std::unique_ptr<ModuleHost>> modules_;
    std::vector<Instance>                                       instances_;
};

} // namespace stringra::logic
