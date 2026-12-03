#include "stringra/editor_core/PieController.h"

#include "stringra/core/Log.h"
#include "stringra/scene/Serialization.h"
#include "stringra/scene/components/CameraComponent.h"

#if defined(STRINGRA_AUDIO_AVAILABLE)
#include "stringra/audio/AudioSystem.h"
#endif
#if defined(STRINGRA_LOGIC_AVAILABLE)
#include "stringra/logic/LogicSystem.h"
#endif
#if defined(STRINGRA_NET_AVAILABLE)
#include "stringra/net/NetworkRuntime.h"
#endif

#include <nlohmann/json.hpp>

namespace stringra::editor {

PieController::PieController() = default;
PieController::~PieController() = default;

bool PieController::Start(stringra::scene::World& editorWorld, std::string* error) {
    return Start(editorWorld, PieOptions{}, error);
}

bool PieController::Start(stringra::scene::World& editorWorld, const PieOptions& options,
                          std::string* error) {
    if (state_ != PlayState::Stopped) return true;

    if (editorWorld.Registry().view<stringra::scene::CameraComponent>().empty()) {
        if (error != nullptr) *error = "scene has no camera; add a Camera entity to play";
        return false;
    }

    nlohmann::json sceneJson;
    auto toJson = stringra::scene::WorldToJSON(editorWorld, sceneJson);
    if (!toJson.ok()) {
        if (error != nullptr) *error = toJson.error().message;
        return false;
    }
    snapshotJson_ = sceneJson.dump();

    runtimeWorld_ = std::make_unique<stringra::scene::World>();
    auto fromJson = stringra::scene::WorldFromJSON(sceneJson, *runtimeWorld_);
    if (!fromJson.ok()) {
        runtimeWorld_.reset();
        snapshotJson_.clear();
        if (error != nullptr) *error = fromJson.error().message;
        return false;
    }

    physicsDebug_ = options.physicsDebug;

#if defined(STRINGRA_PHYSICS_AVAILABLE)
    physics_ = std::make_unique<stringra::physics::PhysicsSystem>(*runtimeWorld_);
    physics_->SyncBodiesFromWorld();
    physics_->SetDebugDrawEnabled(physicsDebug_);
#endif

#if defined(STRINGRA_AUDIO_AVAILABLE)
    stringra::audio::AudioSystem::Desc audioDesc;
    audioDesc.nullDevice = options.nullAudio;
    audioDesc.resolveClip = options.resolveClip;
    audio_ = std::make_unique<stringra::audio::AudioSystem>(*runtimeWorld_, audioDesc);
    if (!audio_->IsValid()) {
        STRINGRA_LOG_WARN("editor", "PIE audio unavailable: {}", audio_->LastError());
    } else {
        audio_->PlayAllOnStart();
    }
#endif

#if defined(STRINGRA_LOGIC_AVAILABLE)
    logic_ = std::make_unique<stringra::logic::LogicSystem>(*runtimeWorld_, options.moduleDirectory);
#if defined(STRINGRA_AUDIO_AVAILABLE)
    if (audio_) {
        logic_->SetAudioCallbacks(
            [this](stringra::EntityId entity) { return audio_->Play(entity); },
            [this](stringra::EntityId entity) { audio_->Stop(entity); });
    }
#endif
#if defined(STRINGRA_NET_AVAILABLE)
    if (options.network != nullptr) {
        stringra::net::NetworkRuntime* network = options.network;
        logic_->SetNetworkCallbacks(
            [network](std::uint64_t entity, std::uint16_t messageId, const void* data,
                      std::uint32_t size) {
                return network->SendCustom(entity, messageId, data, size);
            },
            [network](std::uint64_t entity, std::uint16_t* outMessageId, void* buffer,
                      std::uint32_t capacity) {
                return network->ReceiveCustom(entity, outMessageId, buffer, capacity);
            },
            [network] { return network->IsConnected(); },
            [network] { return network->Role() == stringra::net::NetworkRole::Server; });
    }
#endif
    auto created = logic_->CreateInstances();
    if (!created.ok()) {
        STRINGRA_LOG_WARN("editor", "PIE logic instances: {}", created.error().message);
    }
#endif

    state_ = PlayState::Playing;
    STRINGRA_LOG_INFO("editor", "PIE started ({} entities)", runtimeWorld_->EntityCount());
    return true;
}

void PieController::Pause() {
    if (state_ == PlayState::Playing) {
        state_ = PlayState::Paused;
#if defined(STRINGRA_AUDIO_AVAILABLE)
        if (audio_) audio_->PauseAll();
#endif
        STRINGRA_LOG_INFO("editor", "PIE paused");
    }
}

void PieController::Resume() {
    if (state_ == PlayState::Paused) {
        state_ = PlayState::Playing;
#if defined(STRINGRA_AUDIO_AVAILABLE)
        if (audio_) audio_->ResumeAll();
#endif
        STRINGRA_LOG_INFO("editor", "PIE resumed");
    }
}

void PieController::Stop() {
    if (state_ == PlayState::Stopped) return;
    state_ = PlayState::Stopped;

#if defined(STRINGRA_LOGIC_AVAILABLE)
    if (logic_) {
        logic_->DestroyInstances();
        logic_.reset();
    }
#endif
#if defined(STRINGRA_AUDIO_AVAILABLE)
    if (audio_) {
        audio_->StopAll();
        audio_.reset();
    }
#endif
#if defined(STRINGRA_PHYSICS_AVAILABLE)
    physics_.reset();
#endif
    runtimeWorld_.reset();
    STRINGRA_LOG_INFO("editor", "PIE stopped");
}

void PieController::Tick(float deltaSeconds) {
    if (state_ != PlayState::Playing) return;

#if defined(STRINGRA_LOGIC_AVAILABLE)
    if (logic_) logic_->Update(deltaSeconds);
#endif
#if defined(STRINGRA_PHYSICS_AVAILABLE)
    if (physics_) {
        physics_->Step(deltaSeconds);
        const float fixed = physics_->FixedStep();
        const float alpha = fixed > 0.0f ? physics_->Accumulator() / fixed : 1.0f;
        physics_->WriteBackTransforms(alpha);
    }
#endif
#if defined(STRINGRA_AUDIO_AVAILABLE)
    if (audio_) audio_->Update(deltaSeconds);
#endif
}

std::size_t PieController::PhysicsBodyCount() const {
#if defined(STRINGRA_PHYSICS_AVAILABLE)
    return physics_ ? physics_->BodyCount() : 0;
#else
    return 0;
#endif
}

std::size_t PieController::AudioActiveVoiceCount() const {
#if defined(STRINGRA_AUDIO_AVAILABLE)
    return audio_ ? audio_->ActiveVoiceCount() : 0;
#else
    return 0;
#endif
}

std::size_t PieController::LogicInstanceCount() const {
#if defined(STRINGRA_LOGIC_AVAILABLE)
    return logic_ ? logic_->InstanceCount() : 0;
#else
    return 0;
#endif
}

int PieController::PhysicsStepCount() const {
#if defined(STRINGRA_PHYSICS_AVAILABLE)
    return physics_ ? physics_->StepCount() : 0;
#else
    return 0;
#endif
}

bool PieController::ReloadLogicModule(std::string_view moduleName, std::string_view path,
                                      std::string* error) {
#if defined(STRINGRA_LOGIC_AVAILABLE)
    if (!logic_) {
        if (error != nullptr) *error = "PIE is not running";
        return false;
    }
    auto result = logic_->ReloadModule(std::string(moduleName), std::string(path));
    if (!result.ok()) {
        if (error != nullptr) *error = result.error().message;
        return false;
    }
    return true;
#else
    (void)moduleName;
    (void)path;
    if (error != nullptr) *error = "logic modules are not enabled in this build";
    return false;
#endif
}

void PieController::SetPhysicsDebugDraw(bool enabled) {
    physicsDebug_ = enabled;
#if defined(STRINGRA_PHYSICS_AVAILABLE)
    if (physics_) physics_->SetDebugDrawEnabled(enabled);
#endif
}

bool PieController::IsPhysicsDebugDrawEnabled() const { return physicsDebug_; }

#if defined(STRINGRA_PHYSICS_AVAILABLE)
std::vector<stringra::physics::LineVertex> PieController::DebugLines() const {
    if (!physics_) return {};
    return physics_->BuildDebugLines();
}
#endif

} // namespace stringra::editor
