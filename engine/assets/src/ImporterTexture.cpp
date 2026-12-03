#include "stringra/assets/Importer.h"

#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

#include <filesystem>

namespace stringra::assets {

Result<TextureAsset> ImportTexture(std::string_view absolutePath) {
    const std::string path(absolutePath);
    if (!std::filesystem::exists(path)) {
        return MakeError(ErrorCode::NotFound, "texture file does not exist", path);
    }

    int width = 0;
    int height = 0;
    int channels = 0;
    // 强制 4 通道 RGBA8；纹理坐标与 D3D11 一致（左上角为原点）。
    unsigned char* pixels = stbi_load(path.c_str(), &width, &height, &channels, 4);
    if (pixels == nullptr) {
        const char* reason = stbi_failure_reason();
        return MakeError(ErrorCode::ParseError,
                         std::string("stb_image failed: ") + (reason != nullptr ? reason : "?"),
                         path);
    }
    if (width <= 0 || height <= 0) {
        stbi_image_free(pixels);
        return MakeError(ErrorCode::ParseError, "decoded texture has invalid dimensions", path);
    }

    TextureAsset texture;
    texture.width  = static_cast<std::uint32_t>(width);
    texture.height = static_cast<std::uint32_t>(height);
    texture.sRGB   = true;
    const std::size_t byteCount =
        static_cast<std::size_t>(texture.width) * texture.height * 4u;
    texture.rgba8.assign(pixels, pixels + byteCount);
    stbi_image_free(pixels);
    return texture;
}

Result<TextureAsset> ImportTextureAuto(std::string_view absolutePath) {
    return ImportTexture(absolutePath);
}

} // namespace stringra::assets
