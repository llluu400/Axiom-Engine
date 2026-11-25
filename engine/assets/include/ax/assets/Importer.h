#pragma once

#include "ax/assets/AssetTypes.h"
#include "ax/core/Result.h"

#include <string_view>

namespace ax::assets {

// 所有导入器均为同步，输入为绝对路径。
// 失败返回明确 ErrorCode（NotFound / ParseError / Unsupported / IoError）。

[[nodiscard]] Result<TextureAsset> ImportTexture(std::string_view absolutePath);
[[nodiscard]] Result<MeshAsset>    ImportMesh(std::string_view absolutePath);
[[nodiscard]] Result<MaterialAsset> ImportMaterial(std::string_view absolutePath);
[[nodiscard]] Result<AudioClipAsset> ImportWav(std::string_view absolutePath);

// 按扩展名分发；不支持的类型返回 Unsupported。
[[nodiscard]] Result<TextureAsset> ImportTextureAuto(std::string_view absolutePath);

#if defined(AX_HAS_ASSIMP)
// 由 ImporterAssimp.cpp 提供；仅 AX_ENABLE_ASSETS=ON 且 Assimp 可用时编译。
[[nodiscard]] Result<MeshAsset> ImportMeshWithAssimp(std::string_view absolutePath);
#endif

} // namespace ax::assets
