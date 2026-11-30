#include "ax/editor_core/GpuResourceCache.h"

#include "ax/assets/AssetDatabase.h"
#include "ax/assets/AssetMeta.h"
#include "ax/assets/AssetTypes.h"
#include "ax/assets/Importer.h"
#include "ax/core/Log.h"
#include "ax/core/Path.h"
#include "ax/core/Uuid.h"
#include "ax/editor_core/BuiltinAssets.h"
#include "ax/render/IRenderDevice.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <string>
#include <vector>

namespace ax::editor {

namespace {

bool UploadMesh(ax::render::IRenderDevice& device, ax::render::Mesh& mesh) {
    if (mesh.vertices.empty() || mesh.indices.empty()) return false;

    auto vb = device.CreateBuffer(
        ax::render::BufferDesc{mesh.vertices.size() * ax::render::StandardVertex::SizeBytes,
                               ax::render::BufferUsage::Vertex,
                               ax::render::MemoryUsage::Default,
                               mesh.debugName + "_VB"},
        mesh.vertices.data());
    if (!vb) return false;

    auto ib = device.CreateBuffer(
        ax::render::BufferDesc{mesh.indices.size() * sizeof(std::uint32_t),
                               ax::render::BufferUsage::Index,
                               ax::render::MemoryUsage::Default,
                               mesh.debugName + "_IB"},
        mesh.indices.data());
    if (!ib) return false;

    mesh.vertexBuffer = vb.value();
    mesh.indexBuffer  = ib.value();
    return true;
}

ax::render::Material MakePaletteMaterial(const std::string& name, glm::vec3 albedo, float smoothness) {
    ax::render::Material m;
    m.albedo     = albedo;
    m.smoothness = smoothness;
    m.debugName  = name;
    return m;
}

ax::render::TextureHandle UploadTexture(ax::render::IRenderDevice& device,
                                        const ax::assets::TextureAsset& texture,
                                        std::string_view debugName) {
    if (!texture.IsValid()) return ax::render::kInvalidTexture;
    ax::render::TextureDesc desc;
    desc.width       = texture.width;
    desc.height      = texture.height;
    desc.format      = ax::render::TextureFormat::RGBA8;
    desc.debugName   = std::string(debugName);
    auto result = device.CreateTexture2D(desc, texture.rgba8.data(),
                                         texture.width * 4u);
    return result ? result.value() : ax::render::kInvalidTexture;
}

} // namespace

// ===========================================================================
// GpuResourceCache
// ===========================================================================

bool GpuResourceCache::Initialize(ax::render::IRenderDevice& device,
                                  const PipelineSources& sources) {
    renderDevice = &device;
    ax::render::PipelineDesc desc;
    desc.debugName = "BlinnPhong";

    // 顶点着色器：源码仅在非空时赋值，字节码直接透传。
    if (!sources.blinnPhongVS.source.empty()) {
        desc.vertexShader.source = std::string(sources.blinnPhongVS.source);
    }
    desc.vertexShader.bytecode      = sources.blinnPhongVS.bytecode;
    desc.vertexShader.entryPoint    = sources.blinnPhongVS.entryPoint.empty()
                                      ? std::string("VS_main")
                                      : std::string(sources.blinnPhongVS.entryPoint);
    desc.vertexShader.targetProfile = "vs_5_0";
    desc.vertexShader.debugName     = "BlinnPhong_VS";

    if (!sources.blinnPhongPS.source.empty()) {
        desc.pixelShader.source = std::string(sources.blinnPhongPS.source);
    }
    desc.pixelShader.bytecode      = sources.blinnPhongPS.bytecode;
    desc.pixelShader.entryPoint    = sources.blinnPhongPS.entryPoint.empty()
                                     ? std::string("PS_main")
                                     : std::string(sources.blinnPhongPS.entryPoint);
    desc.pixelShader.targetProfile = "ps_5_0";
    desc.pixelShader.debugName     = "BlinnPhong_PS";
    desc.topology = ax::render::PrimitiveTopology::TriangleList;

    auto pipelineResult = device.CreatePipeline(desc);
    if (!pipelineResult) {
        AX_LOG_CRITICAL("editor", "pipeline creation failed: {}", pipelineResult.error().message);
        return false;
    }
    pipeline = pipelineResult.value();

    // 选中描边管线：扩张法只画背面，深度写关闭，主渲染不受影响。
    // Player 不传描边着色器（outlineVS/PS 均 Empty），直接跳过。
    if (!sources.outlineVS.Empty() && !sources.outlinePS.Empty()) {
        ax::render::PipelineDesc outlineDesc;
        outlineDesc.debugName = "SelectionOutline";
        if (!sources.outlineVS.source.empty()) {
            outlineDesc.vertexShader.source = std::string(sources.outlineVS.source);
        }
        outlineDesc.vertexShader.bytecode      = sources.outlineVS.bytecode;
        outlineDesc.vertexShader.entryPoint    = sources.outlineVS.entryPoint.empty()
                                                 ? std::string("VS_main")
                                                 : std::string(sources.outlineVS.entryPoint);
        outlineDesc.vertexShader.targetProfile = "vs_5_0";
        outlineDesc.vertexShader.debugName     = "Outline_VS";

        if (!sources.outlinePS.source.empty()) {
            outlineDesc.pixelShader.source = std::string(sources.outlinePS.source);
        }
        outlineDesc.pixelShader.bytecode      = sources.outlinePS.bytecode;
        outlineDesc.pixelShader.entryPoint    = sources.outlinePS.entryPoint.empty()
                                                ? std::string("PS_main")
                                                : std::string(sources.outlinePS.entryPoint);
        outlineDesc.pixelShader.targetProfile = "ps_5_0";
        outlineDesc.pixelShader.debugName     = "Outline_PS";
        outlineDesc.topology                  = ax::render::PrimitiveTopology::TriangleList;
        outlineDesc.rasterizer.cullMode       = ax::render::CullMode::Front;
        outlineDesc.depthStencil.depthWriteEnable = false;
        outlineDesc.depthStencil.depthCompare     = ax::render::DepthCompare::LessEqual;

        auto outlineResult = device.CreatePipeline(outlineDesc);
        if (outlineResult) {
            outlinePipeline = outlineResult.value();
        } else {
            // 描边失败不阻断编辑：仅记录，主渲染继续。
            AX_LOG_WARN("editor", "outline pipeline creation failed: {}",
                        outlineResult.error().message);
        }
    }

    for (const auto& info : BuiltinMeshCatalog()) {
        auto mesh = BuildBuiltinMesh(info.id);
        if (!UploadMesh(device, mesh)) {
            AX_LOG_ERROR("editor", "failed to upload builtin mesh {}", info.name);
            continue;
        }
        meshes[info.id] = std::move(mesh);

        glm::vec3 color{0.8f};
        if (info.name == "Cube")        color = glm::vec3(1.00f, 0.55f, 0.25f);
        else if (info.name == "Sphere") color = glm::vec3(0.30f, 0.70f, 1.00f);
        else if (info.name == "Plane")  color = glm::vec3(0.45f, 0.45f, 0.50f);
        materials[info.id] = MakePaletteMaterial(std::string(info.name), color, 0.5f);
    }

    materials[DefaultMaterialId()] =
        MakePaletteMaterial("Default", glm::vec3(0.75f), 0.4f);

    ax::render::SamplerDesc samplerDesc;
    samplerDesc.filter   = ax::render::SamplerDesc::Filter::Linear;
    samplerDesc.addressU = ax::render::SamplerDesc::Address::Wrap;
    samplerDesc.addressV = ax::render::SamplerDesc::Address::Wrap;
    auto samplerResult = device.CreateSampler(samplerDesc);
    if (samplerResult) {
        sampler = samplerResult.value();
    } else {
        AX_LOG_WARN("editor", "sampler creation failed: {}", samplerResult.error().message);
    }

    // 缺失资源占位：洋红棋盘（AC-15）。
    missingTexture = UploadTexture(device, ax::assets::MakeMissingTexture(), "<missing>");
    if (missingTexture == ax::render::kInvalidTexture) {
        AX_LOG_ERROR("editor", "failed to upload missing-asset placeholder texture");
    }
    return true;
}

void GpuResourceCache::Shutdown(ax::render::IRenderDevice& device) {
    for (auto& [id, mesh] : meshes) {
        (void)id;
        if (mesh.vertexBuffer != ax::render::kInvalidBuffer) device.DestroyBuffer(mesh.vertexBuffer);
        if (mesh.indexBuffer  != ax::render::kInvalidBuffer) device.DestroyBuffer(mesh.indexBuffer);
    }
    meshes.clear();
    materials.clear();
    if (pipeline != ax::render::kInvalidPipeline) {
        device.DestroyPipeline(pipeline);
        pipeline = ax::render::kInvalidPipeline;
    }
    if (outlinePipeline != ax::render::kInvalidPipeline) {
        device.DestroyPipeline(outlinePipeline);
        outlinePipeline = ax::render::kInvalidPipeline;
    }
    for (auto& [id, texture] : textures) {
        (void)id;
        if (texture != ax::render::kInvalidTexture) device.DestroyTexture(texture);
    }
    textures.clear();
    if (missingTexture != ax::render::kInvalidTexture) {
        device.DestroyTexture(missingTexture);
        missingTexture = ax::render::kInvalidTexture;
    }
    if (sampler != ax::render::kInvalidSampler) {
        device.DestroySampler(sampler);
        sampler = ax::render::kInvalidSampler;
    }
    renderDevice = nullptr;
}

namespace {

std::string EntityLabel(std::string_view name) {
    return name.empty() ? std::string("<unknown>") : std::string(name);
}

} // namespace

ax::render::Mesh* GpuResourceCache::GetOrLoadMesh(ax::EntityId id,
                                                  std::string_view sourceEntity) {
    if (auto it = meshes.find(id); it != meshes.end()) return &it->second;

    auto fallbackToCube = [&]() -> ax::render::Mesh* {
        const BuiltinMeshInfo* cube = FindBuiltinMesh("Cube");
        if (cube == nullptr) return nullptr;
        auto it = meshes.find(cube->id);
        return it != meshes.end() ? &it->second : nullptr;
    };

    if (assetDb == nullptr || renderDevice == nullptr || id == ax::kInvalidAssetId) {
        return fallbackToCube();
    }

    const ax::AssetMeta* meta = assetDb->Find(id);
    if (meta == nullptr) {
        if (loggedMissing.insert(id).second) {
            AX_LOG_ERROR("asset", "mesh asset {} not found in database; entity '{}'",
                        ToHexId(id), EntityLabel(sourceEntity));
        }
        return fallbackToCube();
    }
    if (meta->type != ax::AssetType::Mesh) {
        if (loggedMissing.insert(id).second) {
            AX_LOG_ERROR("asset", "asset {} is not a mesh (type={}); entity '{}'",
                        ToHexId(id), ToString(meta->type), EntityLabel(sourceEntity));
        }
        return fallbackToCube();
    }

    auto absolute = assetDb->AbsolutePath(*meta);
    if (!absolute.ok()) {
        if (loggedMissing.insert(id).second) {
            AX_LOG_ERROR("asset", "mesh asset {} has invalid path '{}'; entity '{}'",
                        ToHexId(id), meta->sourcePath, EntityLabel(sourceEntity));
        }
        return fallbackToCube();
    }

    auto imported = ax::assets::ImportMesh(absolute.value());
    if (!imported.ok()) {
        if (loggedMissing.insert(id).second) {
            AX_LOG_ERROR("asset", "missing mesh asset {} (path={}): {}; entity '{}'",
                        ToHexId(id), meta->sourcePath, imported.error().message,
                        EntityLabel(sourceEntity));
        }
        return fallbackToCube();
    }

    const ax::assets::MeshAsset& source = imported.value();
    ax::render::Mesh mesh;
    mesh.debugName = meta->sourcePath;
    mesh.vertices.reserve(source.vertices.size());
    for (const ax::assets::MeshVertex& v : source.vertices) {
        ax::render::StandardVertex vertex;
        vertex.position = glm::vec3(v.position[0], v.position[1], v.position[2]);
        vertex.normal   = glm::vec3(v.normal[0], v.normal[1], v.normal[2]);
        vertex.uv       = glm::vec2(v.uv[0], v.uv[1]);
        mesh.vertices.push_back(vertex);
    }
    mesh.indices = source.indices;

    if (!UploadMesh(*renderDevice, mesh)) {
        AX_LOG_ERROR("editor", "failed to upload mesh asset {} ({})",
                     ToHexId(id), meta->sourcePath);
        return fallbackToCube();
    }
    meshes[id] = std::move(mesh);
    AX_LOG_INFO("asset", "loaded mesh {} ({} vertices)", meta->sourcePath,
                meshes[id].vertices.size());
    return &meshes[id];
}

ax::render::Material* GpuResourceCache::GetOrLoadMaterial(ax::EntityId id,
                                                          std::string_view sourceEntity) {
    if (auto it = materials.find(id); it != materials.end()) return &it->second;

    ax::render::Material* fallback = nullptr;
    if (auto it = materials.find(DefaultMaterialId()); it != materials.end()) {
        fallback = &it->second;
    }

    if (assetDb == nullptr || id == ax::kInvalidAssetId) return fallback;

    const ax::AssetMeta* meta = assetDb->Find(id);
    if (meta == nullptr) {
        if (loggedMissing.insert(id).second) {
            AX_LOG_ERROR("asset", "material asset {} not found in database; entity '{}'",
                        ToHexId(id), EntityLabel(sourceEntity));
        }
        return fallback;
    }
    if (meta->type != ax::AssetType::Material) {
        if (loggedMissing.insert(id).second) {
            AX_LOG_ERROR("asset", "asset {} is not a material (type={}); entity '{}'",
                        ToHexId(id), ToString(meta->type), EntityLabel(sourceEntity));
        }
        return fallback;
    }

    auto absolute = assetDb->AbsolutePath(*meta);
    if (!absolute.ok()) {
        if (loggedMissing.insert(id).second) {
            AX_LOG_ERROR("asset", "material asset {} has invalid path '{}'; entity '{}'",
                        ToHexId(id), meta->sourcePath, EntityLabel(sourceEntity));
        }
        return fallback;
    }

    auto imported = ax::assets::ImportMaterial(absolute.value());
    if (!imported.ok()) {
        if (loggedMissing.insert(id).second) {
            AX_LOG_ERROR("asset", "missing material asset {} (path={}): {}; entity '{}'",
                        ToHexId(id), meta->sourcePath, imported.error().message,
                        EntityLabel(sourceEntity));
        }
        return fallback;
    }

    const ax::assets::MaterialAsset& source = imported.value();
    ax::render::Material material;
    material.debugName = source.name.empty() ? meta->sourcePath : source.name;
    material.albedo     = glm::vec3(source.baseColor[0], source.baseColor[1],
                                    source.baseColor[2]);
    material.metallic   = source.metallic;
    material.smoothness = 1.0f - source.roughness;

    if (!source.albedoPath.empty()) {
        const auto textureId = assetDb->FindByPath(source.albedoPath);
        if (textureId.has_value()) {
            material.albedoTextureAsset = *textureId;
            material.albedoTexture =
                GetOrLoadTexture(*textureId, sourceEntity);
        } else {
            // 材质引用了一个没有 `.meta` 的贴图：洋红棋盘 + 明确报错（AC-15）。
            AX_LOG_ERROR("asset",
                         "missing texture '{}' referenced by material {} (entity '{}')",
                         source.albedoPath, ToHexId(id), EntityLabel(sourceEntity));
            material.albedoTexture = missingTexture;
        }
    }

    materials[id] = std::move(material);
    AX_LOG_INFO("asset", "loaded material {} ({})", meta->sourcePath,
                materials[id].debugName);
    return &materials[id];
}

ax::render::TextureHandle GpuResourceCache::GetOrLoadTexture(ax::AssetId id,
                                                             std::string_view sourceEntity) {
    if (auto it = textures.find(id); it != textures.end()) return it->second;

    if (assetDb == nullptr || renderDevice == nullptr || id == ax::kInvalidAssetId) {
        return missingTexture;
    }

    const ax::AssetMeta* meta = assetDb->Find(id);
    if (meta == nullptr) {
        if (loggedMissing.insert(id).second) {
            AX_LOG_ERROR("asset", "missing texture asset {} referenced by entity '{}'",
                        ToHexId(id), EntityLabel(sourceEntity));
        }
        return missingTexture;
    }
    if (meta->type != ax::AssetType::Texture) {
        if (loggedMissing.insert(id).second) {
            AX_LOG_ERROR("asset", "asset {} is not a texture (type={}); entity '{}'",
                        ToHexId(id), ToString(meta->type), EntityLabel(sourceEntity));
        }
        return missingTexture;
    }

    auto absolute = assetDb->AbsolutePath(*meta);
    if (!absolute.ok()) {
        if (loggedMissing.insert(id).second) {
            AX_LOG_ERROR("asset", "texture asset {} has invalid path '{}'; entity '{}'",
                        ToHexId(id), meta->sourcePath, EntityLabel(sourceEntity));
        }
        return missingTexture;
    }

    auto imported = ax::assets::ImportTexture(absolute.value());
    if (!imported.ok()) {
        if (loggedMissing.insert(id).second) {
            AX_LOG_ERROR("asset", "missing texture asset {} (path={}): {}; entity '{}'",
                        ToHexId(id), meta->sourcePath, imported.error().message,
                        EntityLabel(sourceEntity));
        }
        return missingTexture;
    }

    const ax::render::TextureHandle handle =
        UploadTexture(*renderDevice, imported.value(), meta->sourcePath);
    if (handle == ax::render::kInvalidTexture) {
        if (loggedMissing.insert(id).second) {
            AX_LOG_ERROR("asset", "failed to upload texture asset {} ({})",
                        ToHexId(id), meta->sourcePath);
        }
        return missingTexture;
    }
    textures[id] = handle;
    AX_LOG_INFO("asset", "loaded texture {} ({}×{})", meta->sourcePath,
                imported.value().width, imported.value().height);
    return handle;
}

void GpuResourceCache::EvictAsset(ax::render::IRenderDevice& device,
                                  ax::AssetId id) {
    if (auto it = textures.find(id); it != textures.end()) {
        if (it->second != ax::render::kInvalidTexture) device.DestroyTexture(it->second);
        textures.erase(it);
    }
    if (auto it = meshes.find(id); it != meshes.end()) {
        if (it->second.vertexBuffer != ax::render::kInvalidBuffer) {
            device.DestroyBuffer(it->second.vertexBuffer);
        }
        if (it->second.indexBuffer != ax::render::kInvalidBuffer) {
            device.DestroyBuffer(it->second.indexBuffer);
        }
        meshes.erase(it);
    }
    materials.erase(id);
    loggedMissing.erase(id);
}

void GpuResourceCache::ClearAssetCache(ax::render::IRenderDevice& device) {
    for (auto& [id, texture] : textures) {
        (void)id;
        if (texture != ax::render::kInvalidTexture) device.DestroyTexture(texture);
    }
    textures.clear();

    for (auto it = meshes.begin(); it != meshes.end();) {
        const bool builtin = FindBuiltinMeshById(it->first) != nullptr;
        if (builtin) {
            ++it;
            continue;
        }
        if (it->second.vertexBuffer != ax::render::kInvalidBuffer) {
            device.DestroyBuffer(it->second.vertexBuffer);
        }
        if (it->second.indexBuffer != ax::render::kInvalidBuffer) {
            device.DestroyBuffer(it->second.indexBuffer);
        }
        it = meshes.erase(it);
    }
    for (auto it = materials.begin(); it != materials.end();) {
        const bool builtin =
            FindBuiltinMeshById(it->first) != nullptr || it->first == DefaultMaterialId();
        if (builtin) {
            ++it;
            continue;
        }
        it = materials.erase(it);
    }
    loggedMissing.clear();
}

} // namespace ax::editor
