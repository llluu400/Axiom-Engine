#include "stringra/assets/Importer.h"

#include "stringra/core/Path.h"

#include <nlohmann/json.hpp>

#include <cmath>
#include <fstream>
#include <string>

namespace stringra::assets {

namespace {

using json = nlohmann::json;

float Clamp01(float value) {
    return std::min(std::max(value, 0.0f), 1.0f);
}

float FiniteOrDefault(const json& j, const char* key, float fallback) {
    if (!j.contains(key) || !j[key].is_number()) return fallback;
    const float value = j[key].get<float>();
    return std::isfinite(value) ? value : fallback;
}

} // namespace

Result<MaterialAsset> ImportMaterial(std::string_view absolutePath) {
    const std::string path(absolutePath);
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return MakeError(ErrorCode::NotFound, "material file does not exist", path);
    }

    json j;
    try {
        file >> j;
    } catch (const std::exception& e) {
        return MakeError(ErrorCode::ParseError, "invalid .sgrmat json: " + std::string(e.what()),
                         path);
    }

    MaterialAsset material;
    material.name = j.value("name", GetFileStem(path));
    material.roughness = Clamp01(FiniteOrDefault(j, "roughness", 0.5f));
    material.metallic  = Clamp01(FiniteOrDefault(j, "metallic", 0.0f));

    if (j.contains("baseColor") && j["baseColor"].is_array() && j["baseColor"].size() >= 3) {
        for (int i = 0; i < 3; ++i) {
            const float value = j["baseColor"][static_cast<std::size_t>(i)].get<float>();
            material.baseColor[i] = std::isfinite(value) ? Clamp01(value) : 0.8f;
        }
    }
    if (j.contains("albedo") && j["albedo"].is_string()) {
        material.albedoPath = j["albedo"].get<std::string>();
        if (IsAbsolutePath(material.albedoPath)) {
            return MakeError(ErrorCode::InvalidArgument,
                             "material albedo must be project-relative", path);
        }
    }
    return material;
}

} // namespace stringra::assets
