#include "stringra/assets/AssetTypes.h"

namespace stringra::assets {

TextureAsset MakeMissingTexture() {
    constexpr std::uint32_t kSize = 64;
    constexpr std::uint32_t kCell = 8;  // 8×8 棋盘，共 8 格

    TextureAsset texture;
    texture.width  = kSize;
    texture.height = kSize;
    texture.sRGB   = true;
    texture.rgba8.resize(static_cast<std::size_t>(kSize) * kSize * 4u);

    for (std::uint32_t y = 0; y < kSize; ++y) {
        for (std::uint32_t x = 0; x < kSize; ++x) {
            const bool magenta = ((x / kCell) + (y / kCell)) % 2 == 0;
            const std::size_t offset = (static_cast<std::size_t>(y) * kSize + x) * 4u;
            texture.rgba8[offset + 0] = magenta ? 255u : 0u;
            texture.rgba8[offset + 1] = 0u;
            texture.rgba8[offset + 2] = magenta ? 255u : 0u;
            texture.rgba8[offset + 3] = 255u;
        }
    }
    return texture;
}

} // namespace stringra::assets
