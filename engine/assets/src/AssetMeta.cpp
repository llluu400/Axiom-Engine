#include "stringra/assets/AssetMeta.h"

#include <algorithm>
#include <array>
#include <cctype>

namespace stringra {

namespace {

struct TypeName {
    AssetType   type;
    std::string_view name;
};

constexpr std::array<TypeName, 8> kTypeNames = {{
    {AssetType::Unknown, "unknown"},
    {AssetType::Texture, "texture"},
    {AssetType::Mesh, "mesh"},
    {AssetType::Material, "material"},
    {AssetType::AudioClip, "audio"},
    {AssetType::Scene, "scene"},
    {AssetType::LogicModule, "logic_module"},
    {AssetType::Shader, "shader"},
}};

} // namespace

std::string_view ToString(AssetType type) {
    for (const auto& item : kTypeNames) {
        if (item.type == type) return item.name;
    }
    return "unknown";
}

AssetType ParseAssetType(std::string_view text) {
    for (const auto& item : kTypeNames) {
        if (item.name == text) return item.type;
    }
    // 兼容文档中大写写法（例如 "Texture"）。
    for (const auto& item : kTypeNames) {
        if (item.name.size() != text.size()) continue;
        bool match = true;
        for (std::size_t i = 0; i < text.size(); ++i) {
            const char a = static_cast<char>(
                std::tolower(static_cast<unsigned char>(text[i])));
            const char b = static_cast<char>(
                std::tolower(static_cast<unsigned char>(item.name[i])));
            if (a != b) { match = false; break; }
        }
        if (match) return item.type;
    }
    return AssetType::Unknown;
}

AssetType ClassifyAssetExtension(std::string_view extensionLower) {
    if (extensionLower == ".png" || extensionLower == ".jpg" || extensionLower == ".jpeg" ||
        extensionLower == ".tga" || extensionLower == ".bmp") {
        return AssetType::Texture;
    }
    if (extensionLower == ".gltf" || extensionLower == ".glb" || extensionLower == ".obj") {
        return AssetType::Mesh;
    }
    if (extensionLower == ".sgrmat") {
        return AssetType::Material;
    }
    if (extensionLower == ".wav" || extensionLower == ".mp3" || extensionLower == ".flac") {
        return AssetType::AudioClip;
    }
    if (extensionLower == ".sgrscene" || extensionLower == ".sgrscene.json") {
        return AssetType::Scene;
    }
    return AssetType::Unknown;
}

bool IsSupportedAssetExtension(std::string_view extensionLower) {
    return ClassifyAssetExtension(extensionLower) != AssetType::Unknown;
}

std::string_view DefaultImporterForType(AssetType type) {
    switch (type) {
    case AssetType::Texture:  return "texture.stb";
    case AssetType::Mesh:     return "mesh.assimp";
    case AssetType::Material: return "material.sgrmat";
    case AssetType::AudioClip: return "audio.wav";
    default:                   return "";
    }
}

std::string_view DefaultSettingsForType(AssetType type) {
    switch (type) {
    case AssetType::Texture:  return "{\"sRGB\":true,\"mips\":false}";
    case AssetType::Mesh:     return "{\"scale\":1.0}";
    case AssetType::Material: return "{}";
    case AssetType::AudioClip: return "{}";
    default:                   return "{}";
    }
}

} // namespace stringra
