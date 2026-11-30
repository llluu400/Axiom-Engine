#pragma once

#include "ax/core/Types.h"
#include "ax/render/Material.h"
#include "ax/render/Mesh.h"
#include "ax/render/RenderTypes.h"

#include <cstddef>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace ax {
class AssetDatabase;
}

namespace ax::render {
class IRenderDevice;
}

namespace ax::editor {

// 管线着色器来源由应用层提供（editor_core 不依赖具体渲染后端）。
// 优先使用预编译 DXBC；source 非空时供运行时编译回退。
struct ShaderSource {
    std::string_view source;             // 运行期编译用；预编译路径可为空
    std::string_view entryPoint;         // "VS_main" / "PS_main"
    ax::render::ShaderBlobView bytecode; // 预编译 DXBC；空则回退源码编译
    [[nodiscard]] bool Empty() const { return source.empty() && bytecode.Empty(); }
};
struct PipelineSources {
    ShaderSource blinnPhongVS;
    ShaderSource blinnPhongPS;
    ShaderSource outlineVS;  // Empty() 时跳过选中描边管线
    ShaderSource outlinePS;
};

// 编辑器与 Player 共用的 GPU 资源缓存：
// Blinn-Phong 管线 + 按资产 UUID 缓存的网格/材质/纹理。
struct GpuResourceCache {
    ax::render::PipelineHandle pipeline = ax::render::kInvalidPipeline;
    // 选中描边（扩张法，第二 pass；Player 不使用）
    ax::render::PipelineHandle outlinePipeline = ax::render::kInvalidPipeline;

    std::unordered_map<ax::EntityId, ax::render::Mesh>     meshes;
    std::unordered_map<ax::EntityId, ax::render::Material> materials;
    std::unordered_map<ax::AssetId, ax::render::TextureHandle> textures;

    ax::render::SamplerHandle sampler        = ax::render::kInvalidSampler;
    ax::render::TextureHandle missingTexture = ax::render::kInvalidTexture;

    ax::AssetDatabase* assetDb = nullptr;
    ax::render::IRenderDevice* renderDevice = nullptr;  // 非持有，Initialize 时写入
    // 缺失资源只报一次 error，避免每帧刷屏。
    std::unordered_set<ax::AssetId> loggedMissing;

    void SetAssetDatabase(ax::AssetDatabase* db) { assetDb = db; }

    // 上传内置网格 + 创建管线 + 采样器/占位纹理；失败返回 false。
    bool Initialize(ax::render::IRenderDevice& device, const PipelineSources& sources);
    void Shutdown(ax::render::IRenderDevice& device);

    // 按资产 UUID 取网格/材质/纹理；缺失资源回退到 Cube/默认材质/洋红棋盘。
    ax::render::Mesh*     GetOrLoadMesh(ax::EntityId id,
                                        std::string_view sourceEntity = {});
    ax::render::Material* GetOrLoadMaterial(ax::EntityId id,
                                            std::string_view sourceEntity = {});
    ax::render::TextureHandle GetOrLoadTexture(ax::AssetId id,
                                               std::string_view sourceEntity = {});

    [[nodiscard]] ax::render::TextureHandle MissingTexture() const { return missingTexture; }
    [[nodiscard]] ax::render::SamplerHandle Sampler() const { return sampler; }

    // 资源文件变化后丢弃单项 / 全部缓存（下次渲染重新导入）。
    void EvictAsset(ax::render::IRenderDevice& device, ax::AssetId id);
    void ClearAssetCache(ax::render::IRenderDevice& device);
};

} // namespace ax::editor
