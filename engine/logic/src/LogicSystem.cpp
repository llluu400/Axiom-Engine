#include "stringra/logic/LogicSystem.h"

#include "stringra/core/Log.h"
#include "stringra/core/Uuid.h"
#include "stringra/logic/ModuleHost.h"
#include "stringra/scene/components/LogicModuleComponent.h"
#include "stringra/scene/components/TransformComponent.h"

#include <algorithm>
#include <filesystem>
#include <utility>

namespace stringra::logic {

LogicSystem::LogicSystem(stringra::scene::World& world, std::string moduleDirectory)
    : world_(&world), moduleDirectory_(std::move(moduleDirectory)) {
    BuildHostApi();
}

LogicSystem::~LogicSystem() {
    DestroyInstances();
    modules_.clear();
}

void LogicSystem::BuildHostApi() {
    hostApi_.structSize = sizeof(StringraHostApi);
    hostApi_.user = this;
    hostApi_.log = &LogicSystem::HostLog;
    hostApi_.getTransform = &LogicSystem::HostGetTransform;
    hostApi_.setTransform = &LogicSystem::HostSetTransform;
    hostApi_.isKeyDown = &LogicSystem::HostIsKeyDown;
    hostApi_.playAudio = &LogicSystem::HostPlayAudio;
    hostApi_.stopAudio = &LogicSystem::HostStopAudio;
    hostApi_.spawnEntity = &LogicSystem::HostSpawnEntity;
    hostApi_.destroyEntity = &LogicSystem::HostDestroyEntity;
    hostApi_.getDeltaTime = &LogicSystem::HostGetDeltaTime;
    hostApi_.netSend = &LogicSystem::HostNetSend;
    hostApi_.netReceive = &LogicSystem::HostNetReceive;
    hostApi_.netIsConnected = &LogicSystem::HostNetIsConnected;
    hostApi_.netIsServer = &LogicSystem::HostNetIsServer;
}

std::string LogicSystem::ResolveModulePath(const std::string& moduleName) const {
    namespace fs = std::filesystem;
    if (moduleName.empty()) return {};
    if (moduleName.find('/') != std::string::npos ||
        moduleName.find('\\') != std::string::npos ||
        moduleName.find('.') != std::string::npos) {
        return fs::exists(moduleName) ? moduleName : std::string();
    }

#if defined(_WIN32)
    const std::string prefix = moduleName;
    const std::string extension = ".dll";
#elif defined(__APPLE__)
    const std::string prefix = "lib" + moduleName;
    const std::string extension = ".dylib";
#else
    const std::string prefix = "lib" + moduleName;
    const std::string extension = ".so";
#endif

    // 热重载会在同目录写带时间戳的新库（Windows 无法覆盖已加载的 DLL），
    // 因此选择前缀匹配且修改时间最新的文件。
    const fs::path directory =
        moduleDirectory_.empty() ? fs::current_path() : fs::path(moduleDirectory_);
    fs::path newest;
    fs::file_time_type newestTime{};
    bool found = false;
    if (fs::is_directory(directory)) {
        for (const auto& entry : fs::directory_iterator(directory)) {
            if (!entry.is_regular_file()) continue;
            const std::string filename = entry.path().filename().string();
            if (filename.size() <= extension.size()) continue;
            if (filename.compare(filename.size() - extension.size(), extension.size(),
                                 extension) != 0) {
                continue;
            }
            const std::string stem =
                filename.substr(0, filename.size() - extension.size());
            const bool matchesPrefix =
                stem == prefix ||
                (stem.size() > prefix.size() && stem[prefix.size()] == '_' &&
                 stem.compare(0, prefix.size(), prefix) == 0);
            if (!matchesPrefix) continue;
            const auto writeTime = entry.last_write_time();
            if (!found || writeTime > newestTime) {
                found = true;
                newest = entry.path();
                newestTime = writeTime;
            }
        }
    }
    if (found) return newest.string();

    // 目录不存在或没有产物时，仍尝试约定文件名（便于外部预先放置库）。
    const std::string baseName = prefix + extension;
    const fs::path candidate = directory / baseName;
    return fs::exists(candidate) ? candidate.string() : std::string();
}

Result<void> LogicSystem::LoadModule(const std::string& moduleName,
                                     const std::string& path) {
    if (moduleName.empty()) {
        return Result<void>(MakeError(ErrorCode::InvalidArgument, "module name is empty"));
    }
    if (modules_.find(moduleName) != modules_.end()) {
        return Result<void>(MakeError(ErrorCode::AlreadyExists,
                                      "module already loaded", moduleName));
    }

    std::string resolved = path;
    if (resolved.empty()) resolved = ResolveModulePath(moduleName);
    if (resolved.empty()) {
        return Result<void>(MakeError(ErrorCode::NotFound,
                                      "module file not found", moduleName));
    }

    auto loaded = ModuleHost::Load(resolved);
    if (!loaded.ok()) {
        STRINGRA_LOG_ERROR("logic", "load module '{}' failed: {}", moduleName,
                     loaded.error().message);
        return Result<void>(loaded.error());
    }

    modules_.emplace(moduleName, std::move(loaded.value()));
    STRINGRA_LOG_INFO("logic", "module '{}' loaded from {}", moduleName, resolved);
    return Result<void>();
}

Result<void> LogicSystem::ReloadModule(const std::string& moduleName,
                                       const std::string& path) {
    std::string resolved = path;
    if (resolved.empty()) resolved = ResolveModulePath(moduleName);
    if (resolved.empty()) {
        return Result<void>(MakeError(ErrorCode::NotFound,
                                      "module file not found", moduleName));
    }

    // 先加载新库再替换；失败时旧模块与实例保持原状。
    auto loaded = ModuleHost::Load(resolved);
    if (!loaded.ok()) {
        STRINGRA_LOG_ERROR("logic", "reload module '{}' failed: {}", moduleName,
                     loaded.error().message);
        return Result<void>(loaded.error());
    }

    for (auto it = instances_.begin(); it != instances_.end();) {
        if (it->moduleName != moduleName) {
            ++it;
            continue;
        }
        auto oldModule = modules_.find(moduleName);
        if (oldModule != modules_.end()) {
            oldModule->second->DestroyInstance(it->handle);
        }
        it = instances_.erase(it);
    }

    modules_[moduleName] = std::move(loaded.value());
    STRINGRA_LOG_INFO("logic", "module '{}' reloaded from {}", moduleName, resolved);

    const auto createResult = CreateInstances();
    if (!createResult.ok()) return createResult;
    return Result<void>();
}

void LogicSystem::RemoveModule(const std::string& moduleName) {
    for (auto it = instances_.begin(); it != instances_.end();) {
        if (it->moduleName != moduleName) {
            ++it;
            continue;
        }
        auto module = modules_.find(moduleName);
        if (module != modules_.end()) module->second->DestroyInstance(it->handle);
        it = instances_.erase(it);
    }
    modules_.erase(moduleName);
}

bool LogicSystem::HasModule(std::string_view moduleName) const {
    return modules_.find(std::string(moduleName)) != modules_.end();
}

Result<void> LogicSystem::CreateInstances() {
    auto view = world_->Registry().view<stringra::scene::LogicModuleComponent>();
    for (auto handle : view) {
        const auto& component =
            world_->Registry().get<stringra::scene::LogicModuleComponent>(handle);
        if (!component.enabled) continue;

        const auto& uuid = world_->Registry().get<stringra::scene::UuidComponent>(handle).uuid;
        const bool exists = std::any_of(
            instances_.begin(), instances_.end(),
            [uuid](const Instance& instance) { return instance.entity == uuid; });
        if (exists) continue;

        if (!HasModule(component.moduleName)) {
            const auto loadResult = LoadModule(component.moduleName);
            if (!loadResult.ok()) {
                STRINGRA_LOG_WARN("logic", "skip entity {}: module '{}' unavailable",
                            stringra::ToHexId(uuid), component.moduleName);
                continue;
            }
        }

        auto moduleIt = modules_.find(component.moduleName);
        if (moduleIt == modules_.end()) continue;

        void* instanceHandle = moduleIt->second->CreateInstance(
            &hostApi_, uuid, component.propertiesJson);
        if (instanceHandle == nullptr) {
            STRINGRA_LOG_ERROR("logic", "module '{}' returned null instance for {}",
                         component.moduleName, stringra::ToHexId(uuid));
            continue;
        }
        instances_.push_back({instanceHandle, component.moduleName, uuid});
    }
    return Result<void>();
}

void LogicSystem::Update(float deltaSeconds) {
    lastDelta_ = deltaSeconds;
    for (auto& instance : instances_) {
        auto moduleIt = modules_.find(instance.moduleName);
        if (moduleIt == modules_.end()) continue;
        moduleIt->second->UpdateInstance(instance.handle, deltaSeconds);
    }

    // 模块可能在 update 中 DestroyEntity；帧边界清理后同步实例表。
    world_->ApplyPending();

    for (auto it = instances_.begin(); it != instances_.end();) {
        auto entity = world_->FindByUUID(it->entity);
        if (!entity.IsValid() || !entity.Has<stringra::scene::LogicModuleComponent>()) {
            auto moduleIt = modules_.find(it->moduleName);
            if (moduleIt != modules_.end()) {
                moduleIt->second->DestroyInstance(it->handle);
            }
            it = instances_.erase(it);
            continue;
        }
        ++it;
    }

    const auto createResult = CreateInstances();
    if (!createResult.ok()) {
        STRINGRA_LOG_WARN("logic", "create instances after update failed: {}",
                    createResult.error().message);
    }
}

void LogicSystem::DestroyInstances() {
    for (auto& instance : instances_) {
        auto moduleIt = modules_.find(instance.moduleName);
        if (moduleIt == modules_.end()) continue;
        moduleIt->second->DestroyInstance(instance.handle);
    }
    instances_.clear();
}

void LogicSystem::SetAudioCallbacks(PlayAudioFn play, StopAudioFn stop) {
    playAudio_ = std::move(play);
    stopAudio_ = std::move(stop);
}

void LogicSystem::SetNetworkCallbacks(NetSendFn send, NetReceiveFn receive,
                                      NetStatusFn connected, NetStatusFn isServer) {
    netSend_ = std::move(send);
    netReceive_ = std::move(receive);
    netConnected_ = std::move(connected);
    netIsServer_ = std::move(isServer);
}

int LogicSystem::HostNetSend(void* user, std::uint64_t entity, std::uint16_t messageId,
                             const void* data, std::uint32_t size) {
    if (user == nullptr) return -1;
    auto* system = static_cast<LogicSystem*>(user);
    if (!system->netSend_) return -1;
    return system->netSend_(entity, messageId, data, size);
}

std::uint32_t LogicSystem::HostNetReceive(void* user, std::uint64_t entity,
                                          std::uint16_t* outMessageId, void* buffer,
                                          std::uint32_t capacity) {
    if (user == nullptr) return 0;
    auto* system = static_cast<LogicSystem*>(user);
    if (!system->netReceive_) return 0;
    return system->netReceive_(entity, outMessageId, buffer, capacity);
}

int LogicSystem::HostNetIsConnected(void* user) {
    if (user == nullptr) return 0;
    auto* system = static_cast<LogicSystem*>(user);
    return system->netConnected_ && system->netConnected_() ? 1 : 0;
}

int LogicSystem::HostNetIsServer(void* user) {
    if (user == nullptr) return 0;
    auto* system = static_cast<LogicSystem*>(user);
    return system->netIsServer_ && system->netIsServer_() ? 1 : 0;
}

void LogicSystem::HostLog(void* user, int level, const char* message) {
    (void)user;
    if (message == nullptr) return;
    switch (level) {
        case STRINGRA_LOG_TRACE: STRINGRA_LOG_TRACE("module", "{}", message); break;
        case STRINGRA_LOG_DEBUG: STRINGRA_LOG_DEBUG("module", "{}", message); break;
        case STRINGRA_LOG_INFO:  STRINGRA_LOG_INFO("module", "{}", message); break;
        case STRINGRA_LOG_WARN:  STRINGRA_LOG_WARN("module", "{}", message); break;
        default:           STRINGRA_LOG_ERROR("module", "{}", message); break;
    }
}

int LogicSystem::HostGetTransform(void* user, std::uint64_t entityUuid,
                                  StringraTransform* out) {
    if (user == nullptr || out == nullptr) return 0;
    auto* system = static_cast<LogicSystem*>(user);
    auto entity = system->world_->FindByUUID(entityUuid);
    if (!entity.IsValid()) return 0;
    auto* transform = entity.Get<stringra::scene::TransformComponent>();
    if (transform == nullptr) return 0;
    out->position = {transform->position.x, transform->position.y, transform->position.z};
    out->rotation[0] = transform->rotation.x;
    out->rotation[1] = transform->rotation.y;
    out->rotation[2] = transform->rotation.z;
    out->rotation[3] = transform->rotation.w;
    out->scale = {transform->scale.x, transform->scale.y, transform->scale.z};
    return 1;
}

int LogicSystem::HostSetTransform(void* user, std::uint64_t entityUuid,
                                  const StringraTransform* in) {
    if (user == nullptr || in == nullptr) return 0;
    auto* system = static_cast<LogicSystem*>(user);
    auto entity = system->world_->FindByUUID(entityUuid);
    if (!entity.IsValid()) return 0;
    auto* transform = entity.Get<stringra::scene::TransformComponent>();
    if (transform == nullptr) return 0;
    transform->position = glm::vec3(in->position.x, in->position.y, in->position.z);
    transform->rotation = glm::quat(in->rotation[3], in->rotation[0],
                                    in->rotation[1], in->rotation[2]);
    transform->scale = glm::vec3(in->scale.x, in->scale.y, in->scale.z);
    return 1;
}

int LogicSystem::HostIsKeyDown(void* user, int key) {
    if (user == nullptr) return 0;
    auto* system = static_cast<LogicSystem*>(user);
    return system->keyDown_ && system->keyDown_(key) ? 1 : 0;
}

int LogicSystem::HostPlayAudio(void* user, std::uint64_t entityUuid) {
    if (user == nullptr) return -1;
    auto* system = static_cast<LogicSystem*>(user);
    if (!system->playAudio_) return -1;
    auto result = system->playAudio_(entityUuid);
    return result.ok() ? 0 : -1;
}

void LogicSystem::HostStopAudio(void* user, std::uint64_t entityUuid) {
    if (user == nullptr) return;
    auto* system = static_cast<LogicSystem*>(user);
    if (system->stopAudio_) system->stopAudio_(entityUuid);
}

std::uint64_t LogicSystem::HostSpawnEntity(void* user, const char* name) {
    if (user == nullptr) return stringra::kInvalidEntityId;
    auto* system = static_cast<LogicSystem*>(user);
    auto entity = system->world_->CreateEntity(name != nullptr ? name : "Entity");
    entity.Add<stringra::scene::TransformComponent>();
    return entity.uuid;
}

int LogicSystem::HostDestroyEntity(void* user, std::uint64_t entityUuid) {
    if (user == nullptr) return 0;
    auto* system = static_cast<LogicSystem*>(user);
    auto entity = system->world_->FindByUUID(entityUuid);
    if (!entity.IsValid()) return 0;
    system->world_->DestroyEntity(entity);
    return 1;
}

float LogicSystem::HostGetDeltaTime(void* user) {
    if (user == nullptr) return 0.0f;
    return static_cast<LogicSystem*>(user)->lastDelta_;
}

} // namespace stringra::logic
