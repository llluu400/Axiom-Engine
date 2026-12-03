#include "stringra/editor_core/GpuResourceCache.h"

#include "stringra/assets/AssetDatabase.h"
#include "stringra/assets/AssetMeta.h"
#include "stringra/assets/AssetTypes.h"
#include "stringra/assets/Importer.h"
#include "stringra/core/Log.h"
#include "stringra/core/Path.h"
#include "stringra/core/Uuid.h"
#include "stringra/editor_core/BuiltinAssets.h"
#include "stringra/render/IRenderDevice.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <string>
#include <vector>

namespace stringra::editor {

namespace {

bool UploadMesh(stringra::render::IRenderDevice& device, stringra::render::Mesh& mesh) {
    if (mesh.vertices.empty() || mesh.indices.empty()) return false;

    auto vb = device.CreateBuffer(
        stringra::render::BufferDesc{mesh.vertices.size() * stringra::render::StandardVertex::SizeBytes,
                               stringra::render::BufferUsage::Vertex,
                               stringra::render::MemoryUsage::Default,
                               mesh.debugName + "_VB"},
        mesh.vertices.data());
    if (!vb) return false;

    auto ib = device.CreateBuffer(
        stringra::render::BufferDesc{mesh.indices.size() * sizeof(std::uint32_t),
                               stringra::render::BufferUsage::Index,
                               stringra::render::MemoryUsage::Default,
                               mesh.debugName + "_IB"},
        mesh.indices.data());
    if (!ib) return false;

    mesh.vertexBuffer = vb.value();
    mesh.indexBuffer  = ib.value();
    return true;
}

stringra::render::Material MakePaletteMaterial(const std::string& name, glm::vec3 albedo, float smoothness) {
    stringra::render::Material m;
    m.albedo     = albedo;
    m.smoothness = smoothness;
    m.debugName  = name;
    return m;
}

stringra::render::TextureHandle UploadTexture(stringra::render::IRenderDevice& device,
                                        const stringra::assets::TextureAsset& texture,
                                        std::string_view debugName) {
    if (!texture.IsValid()) return stringra::render::kInvalidTexture;
    stringra::render::TextureDesc desc;
    desc.width       = texture.width;
    desc.height      = texture.height;
    desc.format      = stringra::render::TextureFormat::RGBA8;
    desc.debugName   = std::string(debugName);
    auto result = device.CreateTexture2D(desc, texture.rgba8.data(),
                                         texture.width * 4u);
    return result ? result.value() : stringra::render::kInvalidTexture;
}

} // namespace

// ===========================================================================
// GpuResourceCache
// ===========================================================================

bool GpuResourceCache::Initialize(stringra::render::IRenderDevice& device,
                                  const PipelineSources& sources) {
    renderDevice = &device;

    // 把应用层提供的 ShaderSource 填入 ShaderDesc：
    // source 仅非空时赋值，entryPoint 空则回退到默认入口。
    auto applyShader = [](stringra::render::ShaderDesc& desc,
                          const stringra::editor::ShaderSource& source,
                          std::string_view defaultEntryPoint,
                          std::string_view targetProfile) {
        if (!source.source.empty()) {
            desc.source = std::string(source.source);
        }
        desc.entryPoint    = source.entryPoint.empty() ? std::string(defaultEntryPoint)
                                                       : std::string(source.entryPoint);
        desc.targetProfile = std::string(targetProfile);
        desc.bytecode      = source.bytecode;
    };

    stringra::render::PipelineDesc desc;
    desc.debugName = "BlinnPhong";
    applyShader(desc.vertexShader, sources.blinnPhongVS, "VS_main", "vs_5_0");
    desc.vertexShader.debugName = "BlinnPhong_VS";
    applyShader(desc.pixelShader, sources.blinnPhongPS, "PS_main", "ps_5_0");
    desc.pixelShader.debugName = "BlinnPhong_PS";
    desc.topology = stringra::render::PrimitiveTopology::TriangleList;

    auto pipelineResult = device.CreatePipeline(desc);
    if (!pipelineResult) {
        STRINGRA_LOG_CRITICAL("editor", "pipeline creation failed: {}", pipelineResult.error().message);
        return false;
    }
    pipeline = pipelineResult.value();

    // 选中描边管线：扩张法只画背面，深度写关闭，主渲染不受影响。
    // Player 不传描边着色器（outlineVS/PS 为空），直接跳过。
    if (!sources.outlineVS.Empty() && !sources.outlinePS.Empty()) {
        stringra::render::PipelineDesc outlineDesc;
        outlineDesc.debugName = "SelectionOutline";
        applyShader(outlineDesc.vertexShader, sources.outlineVS, "VS_main", "vs_5_0");
        outlineDesc.vertexShader.debugName = "Outline_VS";
        applyShader(outlineDesc.pixelShader, sources.outlinePS, "PS_main", "ps_5_0");
        outlineDesc.pixelShader.debugName = "Outline_PS";
        outlineDesc.topology = stringra::render::PrimitiveTopology::TriangleList;
        outlineDesc.rasterizer.cullMode      = stringra::render::CullMode::Front;
        outlineDesc.depthStencil.depthWriteEnable = false;
        outlineDesc.depthStencil.depthCompare     = stringra::render::DepthCompare::LessEqual;

        auto outlineResult = device.CreatePipeline(outlineDesc);
        if (outlineResult) {
            outlinePipeline = outlineResult.value();
        } else {
            // 描边失败不阻断编辑：仅记录，主渲染继续。
            STRINGRA_LOG_WARN("editor", "outline pipeline creation failed: {}",
                        outlineResult.error().message);
        }
    }

    for (const auto& info : BuiltinMeshCatalog()) {
        auto mesh = BuildBuiltinMesh(info.id);
        if (!UploadMesh(device, mesh)) {
            STRINGRA_LOG_ERROR("editor", "failed to upload builtin mesh {}", info.name);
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

    stringra::render::SamplerDesc samplerDesc;
    samplerDesc.filter   = stringra::render::SamplerDesc::Filter::Linear;
    samplerDesc.addressU = stringra::render::SamplerDesc::Address::Wrap;
    samplerDesc.addressV = stringra::render::SamplerDesc::Address::Wrap;
    auto samplerResult = device.CreateSampler(samplerDesc);
    if (samplerResult) {
        sampler = samplerResult.value();
    } else {
        STRINGRA_LOG_WARN("editor", "sampler creation failed: {}", samplerResult.error().message);
    }

    // 缺失资源占位：洋红棋盘（AC-15）。
    missingTexture = UploadTexture(device, stringra::assets::MakeMissingTexture(), "<missing>");
    if (missingTexture == stringra::render::kInvalidTexture) {
        STRINGRA_LOG_ERROR("editor", "failed to upload missing-asset placeholder texture");
    }
    return true;
}

void GpuResourceCache::Shutdown(stringra::render::IRenderDevice& device) {
    for (auto& [id, mesh] : meshes) {
        (void)id;
        if (mesh.vertexBuffer != stringra::render::kInvalidBuffer) device.DestroyBuffer(mesh.vertexBuffer);
        if (mesh.indexBuffer  != stringra::render::kInvalidBuffer) device.DestroyBuffer(mesh.indexBuffer);
    }
    meshes.clear();
    materials.clear();
    if (pipeline != stringra::render::kInvalidPipeline) {
        device.DestroyPipeline(pipeline);
        pipeline = stringra::render::kInvalidPipeline;
    }
    if (outlinePipeline != stringra::render::kInvalidPipeline) {
        device.DestroyPipeline(outlinePipeline);
        outlinePipeline = stringra::render::kInvalidPipeline;
    }
    for (auto& [id, texture] : textures) {
        (void)id;
        if (texture != stringra::render::kInvalidTexture) device.DestroyTexture(texture);
    }
    textures.clear();
    if (missingTexture != stringra::render::kInvalidTexture) {
        device.DestroyTexture(missingTexture);
        missingTexture = stringra::render::kInvalidTexture;
    }
    if (sampler != stringra::render::kInvalidSampler) {
        device.DestroySampler(sampler);
        sampler = stringra::render::kInvalidSampler;
    }
    renderDevice = nullptr;
}

namespace {

std::string EntityLabel(std::string_view name) {
    return name.empty() ? std::string("<unknown>") : std::string(name);
}

} // namespace

stringra::render::Mesh* GpuResourceCache::GetOrLoadMesh(stringra::EntityId id,
                                                  std::string_view sourceEntity) {
    if (auto it = meshes.find(id); it != meshes.end()) return &it->second;

    auto fallbackToCube = [&]() -> stringra::render::Mesh* {
        const BuiltinMeshInfo* cube = FindBuiltinMesh("Cube");
        if (cube == nullptr) return nullptr;
        auto it = meshes.find(cube->id);
        return it != meshes.end() ? &it->second : nullptr;
    };

    if (assetDb == nullptr || renderDevice == nullptr || id == stringra::kInvalidAssetId) {
        return fallbackToCube();
    }

    const stringra::AssetMeta* meta = assetDb->Find(id);
    if (meta == nullptr) {
        if (loggedMissing.insert(id).second) {
            STRINGRA_LOG_ERROR("asset", "mesh asset {} not found in database; entity '{}'",
                        ToHexId(id), EntityLabel(sourceEntity));
        }
        return fallbackToCube();
    }
    if (meta->type != stringra::AssetType::Mesh) {
        if (loggedMissing.insert(id).second) {
            STRINGRA_LOG_ERROR("asset", "asset {} is not a mesh (type={}); entity '{}'",
                        ToHexId(id), ToString(meta->type), EntityLabel(sourceEntity));
        }
        return fallbackToCube();
    }

    auto absolute = assetDb->AbsolutePath(*meta);
    if (!absolute.ok()) {
        if (loggedMissing.insert(id).second) {
            STRINGRA_LOG_ERROR("asset", "mesh asset {} has invalid path '{}'; entity '{}'",
                        ToHexId(id), meta->sourcePath, EntityLabel(sourceEntity));
        }
        return fallbackToCube();
    }

    auto imported = stringra::assets::ImportMesh(absolute.value());
    if (!imported.ok()) {
        if (loggedMissing.insert(id).second) {
            STRINGRA_LOG_ERROR("asset", "missing mesh asset {} (path={}): {}; entity '{}'",
                        ToHexId(id), meta->sourcePath, imported.error().message,
                        EntityLabel(sourceEntity));
        }
        return fallbackToCube();
    }

    const stringra::assets::MeshAsset& source = imported.value();
    stringra::render::Mesh mesh;
    mesh.debugName = meta->sourcePath;
    mesh.vertices.reserve(source.vertices.size());
    for (const stringra::assets::MeshVertex& v : source.vertices) {
        stringra::render::StandardVertex vertex;
        vertex.position = glm::vec3(v.position[0], v.position[1], v.position[2]);
        vertex.normal   = glm::vec3(v.normal[0], v.normal[1], v.normal[2]);
        vertex.uv       = glm::vec2(v.uv[0], v.uv[1]);
        mesh.vertices.push_back(vertex);
    }
    mesh.indices = source.indices;

    if (!UploadMesh(*renderDevice, mesh)) {
        STRINGRA_LOG_ERROR("editor", "failed to upload mesh asset {} ({})",
                     ToHexId(id), meta->sourcePath);
        return fallbackToCube();
    }
    meshes[id] = std::move(mesh);
    STRINGRA_LOG_INFO("asset", "loaded mesh {} ({} vertices)", meta->sourcePath,
                meshes[id].vertices.size());
    return &meshes[id];
}

stringra::render::Material* GpuResourceCache::GetOrLoadMaterial(stringra::EntityId id,
                                                          std::string_view sourceEntity) {
    if (auto it = materials.find(id); it != materials.end()) return &it->second;

    stringra::render::Material* fallback = nullptr;
    if (auto it = materials.find(DefaultMaterialId()); it != materials.end()) {
        fallback = &it->second;
    }

    if (assetDb == nullptr || id == stringra::kInvalidAssetId) return fallback;

    const stringra::AssetMeta* meta = assetDb->Find(id);
    if (meta == nullptr) {
        if (loggedMissing.insert(id).second) {
            STRINGRA_LOG_ERROR("asset", "material asset {} not found in database; entity '{}'",
                        ToHexId(id), EntityLabel(sourceEntity));
        }
        return fallback;
    }
    if (meta->type != stringra::AssetType::Material) {
        if (loggedMissing.insert(id).second) {
            STRINGRA_LOG_ERROR("asset", "asset {} is not a material (type={}); entity '{}'",
                        ToHexId(id), ToString(meta->type), EntityLabel(sourceEntity));
        }
        return fallback;
    }

    auto absolute = assetDb->AbsolutePath(*meta);
    if (!absolute.ok()) {
        if (loggedMissing.insert(id).second) {
            STRINGRA_LOG_ERROR("asset", "material asset {} has invalid path '{}'; entity '{}'",
                        ToHexId(id), meta->sourcePath, EntityLabel(sourceEntity));
        }
        return fallback;
    }

    auto imported = stringra::assets::ImportMaterial(absolute.value());
    if (!imported.ok()) {
        if (loggedMissing.insert(id).second) {
            STRINGRA_LOG_ERROR("asset", "missing material asset {} (path={}): {}; entity '{}'",
                        ToHexId(id), meta->sourcePath, imported.error().message,
                        EntityLabel(sourceEntity));
        }
        return fallback;
    }

    const stringra::assets::MaterialAsset& source = imported.value();
    stringra::render::Material material;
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
            STRINGRA_LOG_ERROR("asset",
                         "missing texture '{}' referenced by material {} (entity '{}')",
                         source.albedoPath, ToHexId(id), EntityLabel(sourceEntity));
            material.albedoTexture = missingTexture;
        }
    }

    materials[id] = std::move(material);
    STRINGRA_LOG_INFO("asset", "loaded material {} ({})", meta->sourcePath,
                materials[id].debugName);
    return &materials[id];
}

stringra::render::TextureHandle GpuResourceCache::GetOrLoadTexture(stringra::AssetId id,
                                                             std::string_view sourceEntity) {
    if (auto it = textures.find(id); it != textures.end()) return it->second;

    if (assetDb == nullptr || renderDevice == nullptr || id == stringra::kInvalidAssetId) {
        return missingTexture;
    }

    const stringra::AssetMeta* meta = assetDb->Find(id);
    if (meta == nullptr) {
        if (loggedMissing.insert(id).second) {
            STRINGRA_LOG_ERROR("asset", "missing texture asset {} referenced by entity '{}'",
                        ToHexId(id), EntityLabel(sourceEntity));
        }
        return missingTexture;
    }
    if (meta->type != stringra::AssetType::Texture) {
        if (loggedMissing.insert(id).second) {
            STRINGRA_LOG_ERROR("asset", "asset {} is not a texture (type={}); entity '{}'",
                        ToHexId(id), ToString(meta->type), EntityLabel(sourceEntity));
        }
        return missingTexture;
    }

    auto absolute = assetDb->AbsolutePath(*meta);
    if (!absolute.ok()) {
        if (loggedMissing.insert(id).second) {
            STRINGRA_LOG_ERROR("asset", "texture asset {} has invalid path '{}'; entity '{}'",
                        ToHexId(id), meta->sourcePath, EntityLabel(sourceEntity));
        }
        return missingTexture;
    }

    auto imported = stringra::assets::ImportTexture(absolute.value());
    if (!imported.ok()) {
        if (loggedMissing.insert(id).second) {
            STRINGRA_LOG_ERROR("asset", "missing texture asset {} (path={}): {}; entity '{}'",
                        ToHexId(id), meta->sourcePath, imported.error().message,
                        EntityLabel(sourceEntity));
        }
        return missingTexture;
    }

    const stringra::render::TextureHandle handle =
        UploadTexture(*renderDevice, imported.value(), meta->sourcePath);
    if (handle == stringra::render::kInvalidTexture) {
        if (loggedMissing.insert(id).second) {
            STRINGRA_LOG_ERROR("asset", "failed to upload texture asset {} ({})",
                        ToHexId(id), meta->sourcePath);
        }
        return missingTexture;
    }
    textures[id] = handle;
    STRINGRA_LOG_INFO("asset", "loaded texture {} ({}×{})", meta->sourcePath,
                imported.value().width, imported.value().height);
    return handle;
}

void GpuResourceCache::EvictAsset(stringra::render::IRenderDevice& device,
                                  stringra::AssetId id) {
    if (auto it = textures.find(id); it != textures.end()) {
        if (it->second != stringra::render::kInvalidTexture) device.DestroyTexture(it->second);
        textures.erase(it);
    }
    if (auto it = meshes.find(id); it != meshes.end()) {
        if (it->second.vertexBuffer != stringra::render::kInvalidBuffer) {
            device.DestroyBuffer(it->second.vertexBuffer);
        }
        if (it->second.indexBuffer != stringra::render::kInvalidBuffer) {
            device.DestroyBuffer(it->second.indexBuffer);
        }
        meshes.erase(it);
    }
    materials.erase(id);
    loggedMissing.erase(id);
}

void GpuResourceCache::ClearAssetCache(stringra::render::IRenderDevice& device) {
    for (auto& [id, texture] : textures) {
        (void)id;
        if (texture != stringra::render::kInvalidTexture) device.DestroyTexture(texture);
    }
    textures.clear();

    for (auto it = meshes.begin(); it != meshes.end();) {
        const bool builtin = FindBuiltinMeshById(it->first) != nullptr;
        if (builtin) {
            ++it;
            continue;
        }
        if (it->second.vertexBuffer != stringra::render::kInvalidBuffer) {
            device.DestroyBuffer(it->second.vertexBuffer);
        }
        if (it->second.indexBuffer != stringra::render::kInvalidBuffer) {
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

} // namespace stringra::editor
