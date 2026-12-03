#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "stringra/audio/AudioSystem.h"
#include "stringra/scene/World.h"
#include "stringra/scene/components/AudioSourceComponent.h"
#include "stringra/scene/components/TransformComponent.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>

namespace {

std::string WriteSilentWav() {
    namespace fs = std::filesystem;
    const fs::path path = fs::temp_directory_path() / "stringra_audio_silence.wav";

    constexpr uint32_t sampleRate = 44100;
    constexpr uint16_t channels = 1;
    constexpr uint16_t bitsPerSample = 16;
    constexpr uint32_t sampleCount = sampleRate / 4;  // 0.25 秒
    const uint32_t dataSize = sampleCount * channels * (bitsPerSample / 8);
    const uint32_t riffSize = 36 + dataSize;

    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    REQUIRE(out.good());
    auto write32 = [&out](uint32_t value) {
        out.write(reinterpret_cast<const char*>(&value), sizeof(value));
    };
    auto write16 = [&out](uint16_t value) {
        out.write(reinterpret_cast<const char*>(&value), sizeof(value));
    };

    out.write("RIFF", 4);
    write32(riffSize);
    out.write("WAVE", 4);
    out.write("fmt ", 4);
    write32(16);
    write16(1);  // PCM
    write16(channels);
    write32(sampleRate);
    write32(sampleRate * channels * (bitsPerSample / 8));
    write16(channels * (bitsPerSample / 8));
    write16(bitsPerSample);
    out.write("data", 4);
    write32(dataSize);
    for (uint32_t i = 0; i < sampleCount; ++i) write16(0);
    out.close();
    return path.string();
}

stringra::scene::Entity AddAudioEntity(stringra::scene::World& world, stringra::AssetId clip) {
    auto entity = world.CreateEntity("Audio");
    entity.Add<stringra::scene::TransformComponent>();
    stringra::scene::AudioSourceComponent source;
    source.clip = clip;
    entity.Add<stringra::scene::AudioSourceComponent>() = source;
    return entity;
}

} // namespace

TEST_CASE("Audio: null-device lifecycle and boundaries", "[audio]") {
    const std::string wavPath = WriteSilentWav();
    stringra::scene::World world;
    auto entity = AddAudioEntity(world, 42);

    stringra::audio::AudioSystem::Desc desc;
    desc.nullDevice = true;
    desc.resolveClip = [wavPath](stringra::AssetId id) {
        return id == 42 ? wavPath : std::string();
    };
    stringra::audio::AudioSystem audio(world, desc);
    REQUIRE(audio.IsValid());
    CHECK(audio.MasterVolume() == Catch::Approx(1.0f));

    auto play = audio.Play(entity.uuid);
    REQUIRE(play.ok());
    CHECK(audio.IsPlaying(entity.uuid));
    CHECK(audio.ActiveVoiceCount() == 1);
    CHECK(audio.DecodedVoiceCount() == 1);

    audio.Pause(entity.uuid);
    CHECK_FALSE(audio.IsPlaying(entity.uuid));
    audio.Resume(entity.uuid);
    CHECK(audio.IsPlaying(entity.uuid));

    audio.SetMasterVolume(2.0f);
    CHECK(audio.MasterVolume() == Catch::Approx(1.0f));
    audio.SetMasterVolume(-1.0f);
    CHECK(audio.MasterVolume() == Catch::Approx(0.0f));
    audio.SetMasterVolume(0.5f);

    audio.Update(1.0f / 60.0f);
    audio.Stop(entity.uuid);
    CHECK_FALSE(audio.IsPlaying(entity.uuid));

    audio.PlayAllOnStart();
    CHECK(audio.ActiveVoiceCount() == 0);  // playOnStart=false

    audio.StopAll();
    CHECK(audio.ActiveVoiceCount() == 0);
}

TEST_CASE("Audio: invalid clip and unresolved clip", "[audio]") {
    stringra::scene::World world;
    auto noClip = AddAudioEntity(world, 0);
    auto unknownClip = AddAudioEntity(world, 99);

    stringra::audio::AudioSystem::Desc desc;
    desc.nullDevice = true;
    desc.resolveClip = [](stringra::AssetId) { return std::string(); };
    stringra::audio::AudioSystem audio(world, desc);
    REQUIRE(audio.IsValid());

    auto result = audio.Play(noClip.uuid);
    REQUIRE_FALSE(result.ok());
    CHECK(result.error().code == stringra::ErrorCode::InvalidArgument);

    result = audio.Play(unknownClip.uuid);
    REQUIRE_FALSE(result.ok());
    CHECK(result.error().code == stringra::ErrorCode::NotFound);

    CHECK_FALSE(audio.Play(stringra::kInvalidEntityId).ok());
}

TEST_CASE("Audio: playOnStart and spatialized voice", "[audio]") {
    const std::string wavPath = WriteSilentWav();
    stringra::scene::World world;
    auto entity = AddAudioEntity(world, 7);
    entity.Get<stringra::scene::AudioSourceComponent>()->playOnStart = true;
    entity.Get<stringra::scene::AudioSourceComponent>()->spatialized = true;

    auto listener = world.CreateEntity("Listener");
    listener.Add<stringra::scene::TransformComponent>();
    listener.Add<stringra::scene::AudioListenerComponent>();

    stringra::audio::AudioSystem::Desc desc;
    desc.nullDevice = true;
    desc.resolveClip = [wavPath](stringra::AssetId) { return wavPath; };
    stringra::audio::AudioSystem audio(world, desc);
    REQUIRE(audio.IsValid());

    audio.PlayAllOnStart();
    CHECK(audio.ActiveVoiceCount() == 1);
    audio.Update(1.0f / 60.0f);
    CHECK(audio.IsPlaying(entity.uuid));
    audio.StopAll();
}
