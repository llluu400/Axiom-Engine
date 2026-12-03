#pragma once

#include "stringra/core/Types.h"

#include <string>
#include <string_view>

namespace stringra {

// 资源类型（与文档 02 §8.1 一致）。
enum class AssetType : std::uint8_t {
    Unknown = 0,
    Texture,
    Mesh,
    Material,
    AudioClip,
    Scene,
    LogicModule,
    Shader,
};

// 每个源文件旁车 `.meta` 的内容。`.meta` 是 AssetId 的唯一来源。
struct AssetMeta {
    AssetId     id = kInvalidAssetId;
    AssetType   type = AssetType::Unknown;
    std::string sourcePath;     // 相对项目根，"/" 分隔，例如 "assets/textures/wood.png"
    std::string importer;       // "texture.stb" / "mesh.assimp" / "material.sgrmat" / "audio.wav"
    std::string settingsJson;   // 导入参数（JSON 文本）
    std::string sourceHash;     // 源文件哈希（FNV-1a 64）
    bool        missing = false;  // 源文件不存在（ID 仍保留）

    [[nodiscard]] bool IsValid() const { return id != kInvalidAssetId; }
};

[[nodiscard]] std::string_view ToString(AssetType type);
[[nodiscard]] AssetType ParseAssetType(std::string_view text);

// 按扩展名（含点，小写）判定资源类型；不支持返回 Unknown。
[[nodiscard]] AssetType ClassifyAssetExtension(std::string_view extensionLower);

// 是否为可导入的源文件（不含 `.meta`）。
[[nodiscard]] bool IsSupportedAssetExtension(std::string_view extensionLower);

// 默认导入器名与设置文本（写入新生成的 `.meta`）。
[[nodiscard]] std::string_view DefaultImporterForType(AssetType type);
[[nodiscard]] std::string_view DefaultSettingsForType(AssetType type);

} // namespace stringra
