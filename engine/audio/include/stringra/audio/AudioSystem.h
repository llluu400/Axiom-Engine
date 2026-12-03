#pragma once

#include "stringra/core/Result.h"
#include "stringra/core/Types.h"
#include "stringra/scene/World.h"

#include <glm/glm.hpp>

#include <cstddef>
#include <functional>
#include <memory>
#include <string>

namespace stringra::audio {

// miniaudio 音频系统（文档 02 §12）。所有播放状态按实体维护；
// nullDevice=true 时用 noDevice 引擎（CI/无声卡环境仍可验证逻辑）。
class AudioSystem {
public:
    struct Desc {
        float masterVolume = 1.0f;
        bool  nullDevice = false;
        // AssetId -> 音频文件绝对路径；空则直接返回空字符串（播放失败）。
        std::function<std::string(stringra::AssetId)> resolveClip;
    };

    explicit AudioSystem(stringra::scene::World& world);
    explicit AudioSystem(stringra::scene::World& world, Desc desc);
    ~AudioSystem();

    AudioSystem(const AudioSystem&) = delete;
    AudioSystem& operator=(const AudioSystem&) = delete;

    [[nodiscard]] bool IsValid() const;
    [[nodiscard]] std::string LastError() const;

    Result<void> Play(stringra::EntityId entity);
    // 资源浏览器/Inspector 试听：与实体无关的一次性播放。
    Result<void> PlayOneShot(stringra::AssetId clip, float volume = 1.0f);
    void StopPreview();
    void Stop(stringra::EntityId entity);
    void Pause(stringra::EntityId entity);
    void Resume(stringra::EntityId entity);
    void StopAll();
    void PauseAll();
    void ResumeAll();
    void PlayAllOnStart();

    // 每帧调用：同步监听者、声源位置与参数。
    void Update(float deltaSeconds);

    void SetMasterVolume(float volume);
    [[nodiscard]] float MasterVolume() const;

    [[nodiscard]] bool IsPlaying(stringra::EntityId entity) const;
    [[nodiscard]] std::size_t ActiveVoiceCount() const;
    [[nodiscard]] std::size_t DecodedVoiceCount() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace stringra::audio
