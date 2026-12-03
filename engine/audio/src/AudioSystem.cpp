#define MINIAUDIO_IMPLEMENTATION
#include <miniaudio.h>

#include "stringra/audio/AudioSystem.h"

#include "stringra/core/Log.h"
#include "stringra/core/Uuid.h"
#include "stringra/scene/components/AudioSourceComponent.h"
#include "stringra/scene/components/CameraComponent.h"
#include "stringra/scene/components/TransformComponent.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace stringra::audio {

namespace {

float ClampVolume(float v) { return std::clamp(v, 0.0f, 1.0f); }
float ClampPitch(float v) { return std::clamp(v, 0.1f, 4.0f); }

glm::vec3 EntityPosition(stringra::scene::World& world, stringra::EntityId uuid) {
    auto entity = world.FindByUUID(uuid);
    if (!entity.IsValid()) return glm::vec3(0.0f);
    if (auto* t = entity.Get<stringra::scene::TransformComponent>()) return t->position;
    return glm::vec3(0.0f);
}

glm::quat EntityRotation(stringra::scene::World& world, stringra::EntityId uuid) {
    auto entity = world.FindByUUID(uuid);
    if (!entity.IsValid()) return glm::quat(1, 0, 0, 0);
    if (auto* t = entity.Get<stringra::scene::TransformComponent>()) return t->rotation;
    return glm::quat(1, 0, 0, 0);
}

} // namespace

struct AudioSystem::Impl {
    struct Voice {
        std::unique_ptr<ma_sound> sound;
        stringra::AssetId clip = 0;
        bool        paused = false;
    };

    stringra::scene::World* world = nullptr;
    Desc              desc;
    ma_engine         engine{};
    bool              engineReady = false;
    std::string       lastError;
    std::unordered_map<stringra::EntityId, Voice> voices;
    std::unique_ptr<ma_sound> previewSound;
    stringra::AssetId previewClip = 0;

    ~Impl() {
        if (previewSound) {
            ma_sound_stop(previewSound.get());
            ma_sound_uninit(previewSound.get());
            previewSound.reset();
        }
        for (auto& [uuid, voice] : voices) {
            (void)uuid;
            if (voice.sound) {
                ma_sound_stop(voice.sound.get());
                ma_sound_uninit(voice.sound.get());
            }
        }
        voices.clear();
        if (engineReady) {
            ma_engine_uninit(&engine);
            engineReady = false;
        }
    }

    Voice* FindVoice(stringra::EntityId uuid) {
        auto it = voices.find(uuid);
        return it == voices.end() ? nullptr : &it->second;
    }

    const stringra::scene::AudioSourceComponent* GetSource(stringra::EntityId uuid) const {
        auto entity = world->FindByUUID(uuid);
        if (!entity.IsValid()) return nullptr;
        return entity.Get<stringra::scene::AudioSourceComponent>();
    }

    void ApplyVoiceParameters(Voice& voice, const stringra::scene::AudioSourceComponent& source,
                              const glm::vec3& position) {
        ma_sound_set_volume(voice.sound.get(), ClampVolume(source.volume) * desc.masterVolume);
        ma_sound_set_pitch(voice.sound.get(), ClampPitch(source.pitch));
        ma_sound_set_spatialization_enabled(voice.sound.get(),
                                            source.spatialized ? MA_TRUE : MA_FALSE);
        ma_sound_set_attenuation_model(voice.sound.get(), ma_attenuation_model_linear);
        ma_sound_set_min_distance(voice.sound.get(), std::max(0.0f, source.minDistance));
        ma_sound_set_max_distance(voice.sound.get(), std::max(source.minDistance, source.maxDistance));
        ma_sound_set_position(voice.sound.get(), position.x, position.y, position.z);
    }

    bool InitEngine() {
        ma_engine_config config = ma_engine_config_init();
        config.noDevice = desc.nullDevice ? MA_TRUE : MA_FALSE;
        config.channels = 2;
        config.sampleRate = 48000;
        const ma_result result = ma_engine_init(&config, &engine);
        if (result != MA_SUCCESS) {
            lastError = "ma_engine_init failed (" + std::to_string(static_cast<int>(result)) + ")";
            STRINGRA_LOG_ERROR("audio", "{}", lastError);
            return false;
        }
        engineReady = true;
        return true;
    }

    void ApplyListener() {
        if (!engineReady) return;
        stringra::EntityId listener = stringra::kInvalidEntityId;
        auto listenerView = world->Registry().view<stringra::scene::AudioListenerComponent>();
        for (auto handle : listenerView) {
            const auto& uuid = world->Registry().get<stringra::scene::UuidComponent>(handle).uuid;
            listener = uuid;
            break;
        }
        if (listener == stringra::kInvalidEntityId) {
            auto cameraView = world->Registry().view<stringra::scene::CameraComponent>();
            for (auto handle : cameraView) {
                const auto& uuid = world->Registry().get<stringra::scene::UuidComponent>(handle).uuid;
                listener = uuid;
                break;
            }
        }
        auto entity = world->FindByUUID(listener);
        if (!entity.IsValid()) return;
        const glm::vec3 position = EntityPosition(*world, listener);
        const glm::quat rotation = EntityRotation(*world, listener);
        const glm::vec3 forward = rotation * glm::vec3(0.0f, 0.0f, -1.0f);
        const glm::vec3 up = rotation * glm::vec3(0.0f, 1.0f, 0.0f);
        ma_engine_listener_set_position(&engine, 0, position.x, position.y, position.z);
        ma_engine_listener_set_direction(&engine, 0, forward.x, forward.y, forward.z);
        ma_engine_listener_set_world_up(&engine, 0, up.x, up.y, up.z);
    }
};

AudioSystem::AudioSystem(stringra::scene::World& world) : AudioSystem(world, Desc()) {}

AudioSystem::AudioSystem(stringra::scene::World& world, Desc desc) : impl_(std::make_unique<Impl>()) {
    impl_->world = &world;
    impl_->desc = std::move(desc);
    impl_->desc.masterVolume = ClampVolume(impl_->desc.masterVolume);
    if (!impl_->InitEngine()) {
        impl_->engineReady = false;
    }
}

AudioSystem::~AudioSystem() = default;

bool AudioSystem::IsValid() const { return impl_->engineReady; }
std::string AudioSystem::LastError() const { return impl_->lastError; }

Result<void> AudioSystem::Play(stringra::EntityId entity) {
    if (!impl_->engineReady) {
        return Result<void>(MakeError(ErrorCode::Unsupported, "audio engine not initialized"));
    }
    const auto* source = impl_->GetSource(entity);
    if (source == nullptr) {
        return Result<void>(MakeError(ErrorCode::NotFound, "AudioSource not found"));
    }
    if (source->clip == 0) {
        return Result<void>(MakeError(ErrorCode::InvalidArgument, "AudioSource clip is empty"));
    }

    auto* existing = impl_->FindVoice(entity);
    if (existing != nullptr && existing->clip != source->clip) {
        ma_sound_stop(existing->sound.get());
        ma_sound_uninit(existing->sound.get());
        impl_->voices.erase(entity);
        existing = nullptr;
    }

    if (existing == nullptr) {
        if (!impl_->desc.resolveClip) {
            return Result<void>(MakeError(ErrorCode::Unsupported, "no clip resolver"));
        }
        const std::string path = impl_->desc.resolveClip(source->clip);
        if (path.empty()) {
            return Result<void>(MakeError(ErrorCode::NotFound, "audio clip path not resolvable"));
        }
        Impl::Voice voice;
        voice.sound = std::make_unique<ma_sound>();
        voice.clip = source->clip;
        const ma_result result = ma_sound_init_from_file(
            &impl_->engine, path.c_str(), MA_SOUND_FLAG_DECODE, nullptr, nullptr,
            voice.sound.get());
        if (result != MA_SUCCESS) {
            impl_->lastError = "ma_sound_init_from_file failed (" +
                               std::to_string(static_cast<int>(result)) + "): " + path;
            STRINGRA_LOG_ERROR("audio", "{}", impl_->lastError);
            return Result<void>(MakeError(ErrorCode::IoError, impl_->lastError));
        }
        ma_sound_set_looping(voice.sound.get(), source->loop ? MA_TRUE : MA_FALSE);
        impl_->voices.emplace(entity, std::move(voice));
    }

    auto* voice = impl_->FindVoice(entity);
    if (voice == nullptr) {
        return Result<void>(MakeError(ErrorCode::Unknown, "voice creation failed"));
    }
    const glm::vec3 position = EntityPosition(*impl_->world, entity);
    impl_->ApplyVoiceParameters(*voice, *source, position);
    ma_sound_seek_to_pcm_frame(voice->sound.get(), 0);
    if (ma_sound_start(voice->sound.get()) != MA_SUCCESS) {
        return Result<void>(MakeError(ErrorCode::Unknown, "ma_sound_start failed"));
    }
    voice->paused = false;
    return Result<void>();
}

void AudioSystem::Stop(stringra::EntityId entity) {
    auto* voice = impl_->FindVoice(entity);
    if (voice == nullptr) return;
    ma_sound_stop(voice->sound.get());
    voice->paused = false;
}

Result<void> AudioSystem::PlayOneShot(stringra::AssetId clip, float volume) {
    if (!impl_->engineReady) {
        return Result<void>(MakeError(ErrorCode::Unsupported, "audio engine not initialized"));
    }
    if (clip == 0) {
        return Result<void>(MakeError(ErrorCode::InvalidArgument, "clip is empty"));
    }
    if (!impl_->desc.resolveClip) {
        return Result<void>(MakeError(ErrorCode::Unsupported, "no clip resolver"));
    }
    const std::string path = impl_->desc.resolveClip(clip);
    if (path.empty()) {
        return Result<void>(MakeError(ErrorCode::NotFound, "audio clip path not resolvable"));
    }

    StopPreview();
    impl_->previewSound = std::make_unique<ma_sound>();
    const ma_result result = ma_sound_init_from_file(
        &impl_->engine, path.c_str(), MA_SOUND_FLAG_DECODE, nullptr, nullptr,
        impl_->previewSound.get());
    if (result != MA_SUCCESS) {
        impl_->previewSound.reset();
        impl_->lastError = "preview init failed (" +
                           std::to_string(static_cast<int>(result)) + "): " + path;
        return Result<void>(MakeError(ErrorCode::IoError, impl_->lastError));
    }
    impl_->previewClip = clip;
    ma_sound_set_volume(impl_->previewSound.get(),
                        ClampVolume(volume) * impl_->desc.masterVolume);
    ma_sound_set_spatialization_enabled(impl_->previewSound.get(), MA_FALSE);
    if (ma_sound_start(impl_->previewSound.get()) != MA_SUCCESS) {
        return Result<void>(MakeError(ErrorCode::Unknown, "preview start failed"));
    }
    return Result<void>();
}

void AudioSystem::StopPreview() {
    if (!impl_->previewSound) return;
    ma_sound_stop(impl_->previewSound.get());
    ma_sound_uninit(impl_->previewSound.get());
    impl_->previewSound.reset();
    impl_->previewClip = 0;
}

void AudioSystem::Pause(stringra::EntityId entity) {
    auto* voice = impl_->FindVoice(entity);
    if (voice == nullptr) return;
    ma_sound_stop(voice->sound.get());
    voice->paused = true;
}

void AudioSystem::Resume(stringra::EntityId entity) {
    auto* voice = impl_->FindVoice(entity);
    if (voice == nullptr) return;
    if (ma_sound_start(voice->sound.get()) == MA_SUCCESS) voice->paused = false;
}

void AudioSystem::StopAll() {
    for (auto& [uuid, voice] : impl_->voices) {
        (void)uuid;
        ma_sound_stop(voice.sound.get());
        voice.paused = false;
    }
}

void AudioSystem::PauseAll() {
    for (auto& [uuid, voice] : impl_->voices) {
        (void)uuid;
        ma_sound_stop(voice.sound.get());
        voice.paused = true;
    }
}

void AudioSystem::ResumeAll() {
    for (auto& [uuid, voice] : impl_->voices) {
        (void)uuid;
        if (ma_sound_start(voice.sound.get()) == MA_SUCCESS) voice.paused = false;
    }
}

void AudioSystem::PlayAllOnStart() {
    auto view = impl_->world->Registry().view<stringra::scene::AudioSourceComponent>();
    for (auto handle : view) {
        const auto& source = impl_->world->Registry().get<stringra::scene::AudioSourceComponent>(handle);
        if (!source.playOnStart) continue;
        const auto& uuid = impl_->world->Registry().get<stringra::scene::UuidComponent>(handle).uuid;
        auto result = Play(uuid);
        if (!result.ok()) {
            STRINGRA_LOG_WARN("audio", "playOnStart failed for {}: {}",
                        stringra::ToHexId(uuid), result.error().message);
        }
    }
}

void AudioSystem::Update(float deltaSeconds) {
    (void)deltaSeconds;
    if (!impl_->engineReady) return;
    impl_->ApplyListener();

    if (impl_->previewSound && ma_sound_at_end(impl_->previewSound.get())) {
        StopPreview();
    }

    for (auto& [uuid, voice] : impl_->voices) {
        const auto* source = impl_->GetSource(uuid);
        if (source == nullptr || voice.sound == nullptr) continue;
        const glm::vec3 position = EntityPosition(*impl_->world, uuid);
        impl_->ApplyVoiceParameters(voice, *source, position);
        if (!voice.paused && ma_sound_at_end(voice.sound.get())) {
            ma_sound_stop(voice.sound.get());
        }
    }
}

void AudioSystem::SetMasterVolume(float volume) {
    impl_->desc.masterVolume = ClampVolume(volume);
    for (auto& [uuid, voice] : impl_->voices) {
        (void)uuid;
        const auto* source = impl_->GetSource(uuid);
        if (source == nullptr || voice.sound == nullptr) continue;
        ma_sound_set_volume(voice.sound.get(),
                            ClampVolume(source->volume) * impl_->desc.masterVolume);
    }
}

float AudioSystem::MasterVolume() const { return impl_->desc.masterVolume; }

bool AudioSystem::IsPlaying(stringra::EntityId entity) const {
    auto it = impl_->voices.find(entity);
    if (it == impl_->voices.end() || it->second.sound == nullptr) return false;
    if (it->second.paused) return false;
    return ma_sound_is_playing(it->second.sound.get()) == MA_TRUE;
}

std::size_t AudioSystem::ActiveVoiceCount() const {
    std::size_t count = 0;
    for (const auto& [uuid, voice] : impl_->voices) {
        (void)uuid;
        if (voice.sound && !voice.paused && ma_sound_is_playing(voice.sound.get()) == MA_TRUE) {
            ++count;
        }
    }
    return count;
}

std::size_t AudioSystem::DecodedVoiceCount() const { return impl_->voices.size(); }

} // namespace stringra::audio
