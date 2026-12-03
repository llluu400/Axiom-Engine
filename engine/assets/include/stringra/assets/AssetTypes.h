#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace stringra::assets {

// CPU 侧纹理：RGBA8，行优先，左上角为原点。
struct TextureAsset {
    std::uint32_t            width = 0;
    std::uint32_t            height = 0;
    std::vector<std::uint8_t> rgba8;
    bool                     sRGB = true;

    [[nodiscard]] bool IsValid() const {
        return width > 0 && height > 0 &&
               rgba8.size() == static_cast<std::size_t>(width) * height * 4u;
    }
};

// 与 stringra::render::StandardVertex 布局一致（位置/法线/UV0）。
// 资源层不依赖渲染层，故独立定义；编辑器负责转换。
struct MeshVertex {
    float position[3] = {0.0f, 0.0f, 0.0f};
    float normal[3]   = {0.0f, 0.0f, 0.0f};
    float uv[2]       = {0.0f, 0.0f};
};

struct MeshSubmesh {
    std::uint32_t firstIndex  = 0;
    std::uint32_t indexCount  = 0;
    std::string   materialName;
};

struct MeshAsset {
    std::string               name;
    std::vector<MeshVertex>   vertices;
    std::vector<std::uint32_t> indices;
    std::vector<MeshSubmesh>  submeshes;

    [[nodiscard]] bool IsValid() const { return !vertices.empty() && !indices.empty(); }
};

// `.sgrmat` 自研材质（文档 02 §8.3）。
struct MaterialAsset {
    std::string name;
    float       baseColor[3] = {0.80f, 0.80f, 0.80f};
    float       roughness    = 0.5f;
    float       metallic     = 0.0f;
    std::string albedoPath;   // 项目相对路径（"assets/textures/wood.png"）或空
};

// AudioClip 只存路径与基本格式；解码由音频系统（M7 miniaudio）负责。
struct AudioClipAsset {
    std::string   sourcePath;
    std::uint32_t sampleRate    = 0;
    std::uint32_t channels      = 0;
    std::uint32_t bitsPerSample = 0;
    std::uint64_t frameCount    = 0;
    double        durationSeconds = 0.0;
};

// 缺失资源占位：64×64 洋红/黑棋盘（RGBA8，sRGB）。
[[nodiscard]] TextureAsset MakeMissingTexture();

} // namespace stringra::assets
