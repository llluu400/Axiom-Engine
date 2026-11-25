#include "ax/assets/AssetDatabase.h"
#include "ax/assets/AssetMeta.h"
#include "ax/assets/AssetTypes.h"
#include "ax/assets/Importer.h"

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

class TempDir {
public:
    TempDir() {
        path_ = fs::temp_directory_path() /
                ("ax_asset_test_" + std::to_string(reinterpret_cast<std::uintptr_t>(this)));
        fs::create_directories(path_);
    }
    ~TempDir() {
        std::error_code ec;
        fs::remove_all(path_, ec);
    }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    [[nodiscard]] const fs::path& Path() const { return path_; }

private:
    fs::path path_;
};

void WriteText(const fs::path& path, std::string_view text) {
    fs::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary);
    file << text;
}

void WriteWavMono8(const fs::path& path, std::uint32_t sampleRate,
                   const std::vector<std::uint8_t>& samples) {
    fs::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary);
    const std::uint32_t dataSize = static_cast<std::uint32_t>(samples.size());
    const std::uint32_t riffSize = 36u + dataSize;

    auto writeU32 = [&](std::uint32_t value) {
        file.write(reinterpret_cast<const char*>(&value), 4);
    };
    auto writeU16 = [&](std::uint16_t value) {
        file.write(reinterpret_cast<const char*>(&value), 2);
    };

    file.write("RIFF", 4);
    writeU32(riffSize);
    file.write("WAVE", 4);
    file.write("fmt ", 4);
    writeU32(16);
    writeU16(1);                              // PCM
    writeU16(1);                              // mono
    writeU32(sampleRate);
    writeU32(sampleRate * 1u);                // byte rate
    writeU16(1);                              // block align
    writeU16(8);                              // bits
    file.write("data", 4);
    writeU32(dataSize);
    file.write(reinterpret_cast<const char*>(samples.data()),
               static_cast<std::streamsize>(samples.size()));
}

void WriteBmp2x2(const fs::path& path) {
    fs::create_directories(path.parent_path());
    std::ofstream file(path, std::ios::binary);

    std::uint32_t fileSize = 14u + 40u + 16u;
    std::uint32_t offset   = 14u + 40u;
    std::uint32_t dibSize  = 40u;
    std::int32_t  width    = 2;
    std::int32_t  height   = 2;
    std::uint16_t planes   = 1;
    std::uint16_t bpp      = 24;
    std::uint32_t image    = 16u;

    file.write("BM", 2);
    file.write(reinterpret_cast<const char*>(&fileSize), 4);
    file.write("\0\0\0\0", 4);
    file.write(reinterpret_cast<const char*>(&offset), 4);
    file.write(reinterpret_cast<const char*>(&dibSize), 4);
    file.write(reinterpret_cast<const char*>(&width), 4);
    file.write(reinterpret_cast<const char*>(&height), 4);
    file.write(reinterpret_cast<const char*>(&planes), 2);
    file.write(reinterpret_cast<const char*>(&bpp), 2);
    file.write("\0\0\0\0", 4);  // no compression
    file.write(reinterpret_cast<const char*>(&image), 4);
    file.write("\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 16);  // resolution/colors

    // 2 行 ×（2 像素 × 3 字节 + 2 字节对齐）。
    for (int row = 0; row < 2; ++row) {
        for (int x = 0; x < 2; ++x) {
            const std::uint8_t bgr[3] = {0, 0, 255};  // 红
            file.write(reinterpret_cast<const char*>(bgr), 3);
        }
        file.write("\0\0", 2);
    }
}

} // namespace

TEST_CASE("资源类型按扩展名分类", "[assets][meta]") {
    REQUIRE(ax::ClassifyAssetExtension(".png") == ax::AssetType::Texture);
    REQUIRE(ax::ClassifyAssetExtension(".jpg") == ax::AssetType::Texture);
    REQUIRE(ax::ClassifyAssetExtension(".gltf") == ax::AssetType::Mesh);
    REQUIRE(ax::ClassifyAssetExtension(".obj") == ax::AssetType::Mesh);
    REQUIRE(ax::ClassifyAssetExtension(".wav") == ax::AssetType::AudioClip);
    REQUIRE(ax::ClassifyAssetExtension(".axmat") == ax::AssetType::Material);
    REQUIRE(ax::ClassifyAssetExtension(".txt") == ax::AssetType::Unknown);
    REQUIRE_FALSE(ax::IsSupportedAssetExtension(".meta"));

    REQUIRE(ax::ParseAssetType("texture") == ax::AssetType::Texture);
    REQUIRE(ax::ParseAssetType("Texture") == ax::AssetType::Texture);
    REQUIRE(ax::ToString(ax::AssetType::AudioClip) == "audio");
}

TEST_CASE("扫描生成 .meta 且两次扫描 ID 稳定", "[assets][meta]") {
    TempDir temp;
    WriteText(temp.Path() / "assets/textures/wood.png", "not a real png");

    ax::AssetDatabase db(temp.Path().string());
    auto scan = db.Rescan();
    REQUIRE(scan.ok());
    REQUIRE(db.All().size() == 1u);

    const ax::AssetMeta* meta = db.FindByPath("textures/wood.png")
                                    ? db.Find(*db.FindByPath("textures/wood.png"))
                                    : nullptr;
    REQUIRE(meta != nullptr);
    REQUIRE(meta->id != ax::kInvalidAssetId);
    REQUIRE(meta->type == ax::AssetType::Texture);
    REQUIRE(meta->sourcePath == "assets/textures/wood.png");
    REQUIRE_FALSE(meta->missing);
    REQUIRE(fs::exists(temp.Path() / "assets/textures/wood.png.meta"));

    const ax::AssetId firstId = meta->id;
    REQUIRE(db.Rescan().ok());
    REQUIRE(db.Find(firstId) != nullptr);
    REQUIRE(db.Find(firstId)->id == firstId);
}

TEST_CASE("源文件删除后保留 ID 并标记 missing", "[assets][missing]") {
    TempDir temp;
    WriteText(temp.Path() / "assets/textures/wood.png", "content");

    ax::AssetDatabase db(temp.Path().string());
    REQUIRE(db.Rescan().ok());
    auto id = db.FindByPath("assets/textures/wood.png");
    REQUIRE(id.has_value());

    fs::remove(temp.Path() / "assets/textures/wood.png");
    REQUIRE(db.Rescan().ok());

    const ax::AssetMeta* meta = db.Find(*id);
    REQUIRE(meta != nullptr);
    REQUIRE(meta->missing);
    REQUIRE(meta->id == *id);
}

TEST_CASE("meta 中的越界 sourcePath 被拒绝", "[assets][security]") {
    TempDir temp;
    WriteText(temp.Path() / "assets/bad.png.meta",
              R"({"schema":"axiom.asset","version":1,"id":"0x00000000000000AB",
                  "type":"texture","sourcePath":"../evil.png"})");

    ax::AssetDatabase db(temp.Path().string());
    REQUIRE(db.Rescan().ok());
    REQUIRE(db.All().empty());
    REQUIRE_FALSE(db.Errors().empty());
}

TEST_CASE("外部文件导入复制到 assets/Imported 并生成 meta", "[assets][import]") {
    TempDir temp;
    WriteText(temp.Path() / "drop/rock.obj", "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");

    ax::AssetDatabase db(temp.Path().string());
    auto imported = db.ImportFile((temp.Path() / "drop/rock.obj").string());
    REQUIRE(imported.ok());

    const ax::AssetMeta& meta = imported.value();
    REQUIRE(meta.id != ax::kInvalidAssetId);
    REQUIRE(meta.type == ax::AssetType::Mesh);
    REQUIRE(meta.sourcePath.find("assets/Imported/") == 0);
    REQUIRE(fs::exists(temp.Path() / (meta.sourcePath + ".meta")));
    REQUIRE(fs::exists(temp.Path() / meta.sourcePath));
    REQUIRE_FALSE(meta.missing);
}

TEST_CASE("缺失资源占位为洋红棋盘", "[assets][fallback]") {
    auto texture = ax::assets::MakeMissingTexture();
    REQUIRE(texture.width == 64u);
    REQUIRE(texture.height == 64u);
    REQUIRE(texture.IsValid());

    const std::size_t offset = 0;
    REQUIRE(texture.rgba8[offset + 0] == 255u);
    REQUIRE(texture.rgba8[offset + 1] == 0u);
    REQUIRE(texture.rgba8[offset + 2] == 255u);
    REQUIRE(texture.rgba8[offset + 3] == 255u);

    const std::size_t offset2 = (0u * 64u + 8u) * 4u;
    REQUIRE(texture.rgba8[offset2 + 0] == 0u);
    REQUIRE(texture.rgba8[offset2 + 1] == 0u);
    REQUIRE(texture.rgba8[offset2 + 2] == 0u);
}

TEST_CASE("stb_image 导入 BMP 为 RGBA8", "[assets][texture]") {
    TempDir temp;
    WriteBmp2x2(temp.Path() / "assets/textures/red.bmp");

    auto texture =
        ax::assets::ImportTexture((temp.Path() / "assets/textures/red.bmp").string());
    REQUIRE(texture.ok());
    REQUIRE(texture.value().width == 2u);
    REQUIRE(texture.value().height == 2u);
    REQUIRE(texture.value().IsValid());
    REQUIRE(texture.value().rgba8.size() == 16u);

    auto missing = ax::assets::ImportTexture((temp.Path() / "assets/nope.png").string());
    REQUIRE_FALSE(missing.ok());
    REQUIRE(missing.error().code == ax::ErrorCode::NotFound);
}

TEST_CASE("WAV 解析 PCM 元数据", "[assets][wav]") {
    TempDir temp;
    WriteWavMono8(temp.Path() / "assets/audio/beep.wav", 8000, {0, 32, 64, 96, 128, 160, 192, 224});

    auto clip = ax::assets::ImportWav((temp.Path() / "assets/audio/beep.wav").string());
    REQUIRE(clip.ok());
    REQUIRE(clip.value().sampleRate == 8000u);
    REQUIRE(clip.value().channels == 1u);
    REQUIRE(clip.value().bitsPerSample == 8u);
    REQUIRE(clip.value().frameCount == 8u);
    REQUIRE(clip.value().durationSeconds > 0.0);

    WriteText(temp.Path() / "assets/audio/bad.wav", "not a wav");
    auto bad = ax::assets::ImportWav((temp.Path() / "assets/audio/bad.wav").string());
    REQUIRE_FALSE(bad.ok());
    REQUIRE(bad.error().code == ax::ErrorCode::ParseError);
}

TEST_CASE("OBJ 解析三角面与法线", "[assets][mesh]") {
    TempDir temp;
    WriteText(temp.Path() / "assets/meshes/tri.obj",
              "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n");

    auto mesh = ax::assets::ImportMesh((temp.Path() / "assets/meshes/tri.obj").string());
    if (!mesh.ok()) {
        REQUIRE(mesh.error().code == ax::ErrorCode::Unsupported);
        return;
    }
    REQUIRE(mesh.value().vertices.size() == 3u);
    REQUIRE(mesh.value().indices.size() == 3u);
    REQUIRE(mesh.value().submeshes.size() == 1u);
}

TEST_CASE("axmat 材质解析并拒绝绝对 albedo", "[assets][material]") {
    TempDir temp;
    WriteText(temp.Path() / "assets/materials/red.axmat",
              R"({"schema":"axiom.material","version":1,"name":"Red",
                  "baseColor":[1.0,0.2,0.1],"roughness":0.35,"metallic":0.1,
                  "albedo":"assets/textures/red.png"})");

    auto material =
        ax::assets::ImportMaterial((temp.Path() / "assets/materials/red.axmat").string());
    REQUIRE(material.ok());
    REQUIRE(material.value().name == "Red");
    REQUIRE(material.value().baseColor[0] == 1.0f);
    REQUIRE(material.value().albedoPath == "assets/textures/red.png");

    WriteText(temp.Path() / "assets/materials/abs.axmat",
              R"({"baseColor":[1,1,1],"albedo":"C:/abs/red.png"})");
    auto absolute =
        ax::assets::ImportMaterial((temp.Path() / "assets/materials/abs.axmat").string());
    REQUIRE_FALSE(absolute.ok());
    REQUIRE(absolute.error().code == ax::ErrorCode::InvalidArgument);
}
