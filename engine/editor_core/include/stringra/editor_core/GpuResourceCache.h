#pragma once

#include "stringra/core/Types.h"
#include "stringra/render/Material.h"
#include "stringra/render/Mesh.h"
#include "stringra/render/RenderTypes.h"

#include <cstddef>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace stringra {
class AssetDatabase;
}

namespace stringra::render {
class IRenderDevice;
}

namespace stringra::editor {

// 管线着色器由应用层提供（editor_core 不依赖具体渲染后端）。
// bytecode 为构建期内嵌的 DXBC；source 仅在运行期编译开启时非空。
struct ShaderSource {
    std::string_view source;
    std::string_view entryPoint;
    stringra::render::ShaderBlobView bytecode;

    [[nodiscard]] bool Empty() const { return source.empty() && bytecode.Empty(); }
};

struct PipelineSources {
    ShaderSource blinnPhongVS;
    ShaderSource blinnPhongPS;
    ShaderSource outlineVS;   // 可空：空则跳过选中描边管线
    ShaderSource outlinePS;
};

// 编辑器与 Player 共用的 GPU 资源缓存：
// Blinn-Phong 管线 + 按资产 UUID 缓存的网格/材质/纹理。
struct GpuResourceCache {
    stringra::render::PipelineHandle pipeline = stringra::render::kInvalidPipeline;
    // 选中描边（扩张法，第二 pass；Player 不使用）
    stringra::render::PipelineHandle outlinePipeline = stringra::render::kInvalidPipeline;

    std::unordered_map<stringra::EntityId, stringra::render::Mesh>     meshes;
    std::unordered_map<stringra::EntityId, stringra::render::Material> materials;
    std::unordered_map<stringra::AssetId, stringra::render::TextureHandle> textures;

    stringra::render::SamplerHandle sampler        = stringra::render::kInvalidSampler;
    stringra::render::TextureHandle missingTexture = stringra::render::kInvalidTexture;

    stringra::AssetDatabase* assetDb = nullptr;
    stringra::render::IRenderDevice* renderDevice = nullptr;  // 非持有，Initialize 时写入
    // 缺失资源只报一次 error，避免每帧刷屏。
    std::unordered_set<stringra::AssetId> loggedMissing;

    void SetAssetDatabase(stringra::AssetDatabase* db) { assetDb = db; }

    // 上传内置网格 + 创建管线 + 采样器/占位纹理；失败返回 false。
    bool Initialize(stringra::render::IRenderDevice& device, const PipelineSources& sources);
    void Shutdown(stringra::render::IRenderDevice& device);

    // 按资产 UUID 取网格/材质/纹理；缺失资源回退到 Cube/默认材质/洋红棋盘。
    stringra::render::Mesh*     GetOrLoadMesh(stringra::EntityId id,
                                        std::string_view sourceEntity = {});
    stringra::render::Material* GetOrLoadMaterial(stringra::EntityId id,
                                            std::string_view sourceEntity = {});
    stringra::render::TextureHandle GetOrLoadTexture(stringra::AssetId id,
                                               std::string_view sourceEntity = {});

    [[nodiscard]] stringra::render::TextureHandle MissingTexture() const { return missingTexture; }
    [[nodiscard]] stringra::render::SamplerHandle Sampler() const { return sampler; }

    // 资源文件变化后丢弃单项 / 全部缓存（下次渲染重新导入）。
    void EvictAsset(stringra::render::IRenderDevice& device, stringra::AssetId id);
    void ClearAssetCache(stringra::render::IRenderDevice& device);
};

} // namespace stringra::editor
