#include "stringra/assets/AssetDatabase.h"

#include "stringra/core/Log.h"
#include "stringra/core/Path.h"
#include "stringra/core/Uuid.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <unordered_set>
#include <utility>

namespace stringra {

namespace {

using json = nlohmann::json;
namespace fs = std::filesystem;

bool StartsWith(std::string_view text, std::string_view prefix) {
    return text.size() >= prefix.size() && text.substr(0, prefix.size()) == prefix;
}

bool IsHiddenEntry(const fs::path& path) {
    const std::string name = path.filename().string();
    return !name.empty() && name.front() == '.';
}

bool HasParentTraversal(std::string_view path) {
    std::size_t start = 0;
    while (start <= path.size()) {
        const std::size_t slash = path.find_first_of("/\\", start);
        const std::string_view part =
            path.substr(start, (slash == std::string_view::npos ? path.size() : slash) - start);
        if (part == "..") return true;
        if (slash == std::string_view::npos) break;
        start = slash + 1;
    }
    return false;
}

} // namespace

AssetDatabase::AssetDatabase(std::string projectRoot) {
    SetProjectRoot(std::move(projectRoot));
}

void AssetDatabase::SetProjectRoot(std::string projectRoot) {
    if (projectRoot.empty()) {
        projectRoot = fs::current_path().generic_string();
    }
    fs::path root(projectRoot);
    if (!root.is_absolute()) {
        root = fs::absolute(root);
    }
    projectRoot_ = NormalizePath(root.lexically_normal().generic_string());
    if (!projectRoot_.empty() && projectRoot_.back() == '/') {
        projectRoot_.pop_back();
    }
}

std::string AssetDatabase::AssetRootDirectory() const {
    return JoinPath(projectRoot_, "assets");
}

std::string AssetDatabase::NormalizeSourcePath(std::string_view path) const {
    std::string normalized = NormalizePath(path);
    while (!normalized.empty() && (normalized.front() == '/' || normalized.front() == '\\')) {
        normalized.erase(normalized.begin());
    }
    if (normalized.empty()) return normalized;
    if (!StartsWith(normalized, "assets/") && normalized != "assets") {
        normalized = "assets/" + normalized;
    }
    return normalized;
}

std::string AssetDatabase::MetaPathFor(std::string_view sourcePath) const {
    auto resolved = ResolveProjectPath(projectRoot_, sourcePath);
    if (!resolved.ok()) return {};
    return resolved.value() + ".meta";
}

Result<std::string> AssetDatabase::AbsolutePath(const AssetMeta& meta) const {
    if (meta.sourcePath.empty() || !StartsWith(meta.sourcePath, "assets/") ||
        HasParentTraversal(meta.sourcePath)) {
        return MakeError(ErrorCode::InvalidArgument, "asset sourcePath is outside assets/",
                         ToHexId(meta.id));
    }
    auto resolved = ResolveProjectPath(projectRoot_, meta.sourcePath);
    if (!resolved.ok()) {
        return MakeError(ErrorCode::InvalidArgument,
                         "asset path escapes project root: " + meta.sourcePath,
                         ToHexId(meta.id));
    }
    return resolved;
}

const AssetMeta* AssetDatabase::Find(AssetId id) const {
    const auto it = byId_.find(id);
    return it == byId_.end() ? nullptr : &assets_[it->second];
}

std::optional<AssetId> AssetDatabase::FindByPath(std::string_view path) const {
    const auto it = byPath_.find(NormalizeSourcePath(path));
    if (it == byPath_.end()) return std::nullopt;
    return assets_[it->second].id;
}

std::string AssetDatabase::ComputeSourceHash(std::string_view absolutePath) const {
    std::ifstream file(std::string(absolutePath), std::ios::binary);
    if (!file) return {};

    // FNV-1a 64：足够检测文件改动，且无额外依赖。
    std::uint64_t hash = 1469598103934665603ull;
    char buffer[4096];
    while (file.read(buffer, sizeof(buffer)) || file.gcount() > 0) {
        const std::streamsize count = file.gcount();
        for (std::streamsize i = 0; i < count; ++i) {
            hash ^= static_cast<std::uint64_t>(static_cast<unsigned char>(buffer[i]));
            hash *= 1099511628211ull;
        }
        if (!file) break;
    }
    char text[32];
    std::snprintf(text, sizeof(text), "%016llx",
                  static_cast<unsigned long long>(hash));
    return text;
}

AssetMeta AssetDatabase::CreateMeta(std::string_view sourcePath, AssetType type) const {
    AssetMeta meta;
    meta.id         = GenerateEntityId();
    meta.type       = type;
    meta.sourcePath = NormalizePath(sourcePath);
    meta.importer   = std::string(DefaultImporterForType(type));
    meta.settingsJson = std::string(DefaultSettingsForType(type));
    auto abs = ResolveProjectPath(projectRoot_, meta.sourcePath);
    if (abs.ok()) {
        meta.sourceHash = ComputeSourceHash(abs.value());
        meta.missing    = !fs::exists(abs.value());
    }
    return meta;
}

Result<AssetMeta> AssetDatabase::ReadMeta(std::string_view absoluteMetaPath,
                                          std::string_view fallbackSourcePath) const {
    std::ifstream file(std::string(absoluteMetaPath), std::ios::binary);
    if (!file) {
        return MakeError(ErrorCode::IoError, "cannot read meta file",
                         std::string(absoluteMetaPath));
    }

    json j;
    try {
        file >> j;
    } catch (const std::exception& e) {
        return MakeError(ErrorCode::ParseError, "invalid meta json: " + std::string(e.what()),
                         std::string(absoluteMetaPath));
    }

    AssetMeta meta;
    if (j.contains("id") && j["id"].is_string()) {
        auto parsed = ParseHexId(j["id"].get<std::string>());
        if (!parsed.ok()) {
            return MakeError(ErrorCode::ParseError, "invalid asset id",
                             std::string(absoluteMetaPath));
        }
        meta.id = parsed.value();
    }
    if (!meta.IsValid()) {
        return MakeError(ErrorCode::ParseError, "meta has no valid id",
                         std::string(absoluteMetaPath));
    }

    const std::string source =
        j.value("sourcePath", std::string(fallbackSourcePath));
    if (IsAbsolutePath(source) || HasParentTraversal(source)) {
        return MakeError(ErrorCode::InvalidArgument,
                         "meta sourcePath must be a relative path without '..'",
                         std::string(absoluteMetaPath));
    }
    meta.sourcePath = NormalizeSourcePath(source);
    if (!StartsWith(meta.sourcePath, "assets/")) {
        return MakeError(ErrorCode::InvalidArgument,
                         "meta sourcePath must live under assets/",
                         std::string(absoluteMetaPath));
    }
    auto resolved = ResolveProjectPath(projectRoot_, meta.sourcePath);
    if (!resolved.ok()) {
        return MakeError(ErrorCode::InvalidArgument,
                         "meta sourcePath escapes project root",
                         std::string(absoluteMetaPath));
    }

    meta.type     = ParseAssetType(j.value("type", std::string("unknown")));
    meta.importer = j.value("importer", std::string(DefaultImporterForType(meta.type)));
    if (j.contains("settings")) {
        meta.settingsJson = j["settings"].dump();
    } else {
        meta.settingsJson = std::string(DefaultSettingsForType(meta.type));
    }
    meta.sourceHash = j.value("sourceHash", std::string());
    meta.missing    = !fs::exists(resolved.value());
    return meta;
}

Result<void> AssetDatabase::WriteMeta(const AssetMeta& meta) const {
    const std::string metaPath = MetaPathFor(meta.sourcePath);
    if (metaPath.empty()) {
        return MakeError(ErrorCode::InvalidArgument, "invalid asset source path",
                         meta.sourcePath);
    }

    fs::path path(metaPath);
    if (path.has_parent_path()) {
        fs::create_directories(path.parent_path());
    }

    json settings = json::object();
    if (!meta.settingsJson.empty()) {
        try {
            settings = json::parse(meta.settingsJson);
        } catch (const std::exception&) {
            settings = json::object();
        }
    }

    json j;
    j["schema"]     = "stringra.asset";
    j["version"]    = 1;
    j["id"]         = ToHexId(meta.id);
    j["type"]       = ToString(meta.type);
    j["sourcePath"] = meta.sourcePath;
    j["importer"]   = meta.importer;
    j["settings"]   = std::move(settings);
    j["sourceHash"] = meta.sourceHash;

    std::ofstream file(metaPath, std::ios::binary | std::ios::trunc);
    if (!file) {
        return MakeError(ErrorCode::IoError, "cannot write meta file", metaPath);
    }
    file << j.dump(2) << '\n';
    if (!file) {
        return MakeError(ErrorCode::IoError, "meta write failed", metaPath);
    }
    return {};
}

Result<void> AssetDatabase::Rescan() {
    assets_.clear();
    byId_.clear();
    byPath_.clear();
    errors_.clear();

    const std::string assetRoot = AssetRootDirectory();
    if (!fs::exists(assetRoot)) {
        // 空项目：没有 assets/ 目录不算错误。
        ++generation_;
        STRINGRA_LOG_INFO("asset", "asset root does not exist yet: {}", assetRoot);
        return {};
    }
    if (!fs::is_directory(assetRoot)) {
        return MakeError(ErrorCode::IoError, "asset root is not a directory", assetRoot);
    }

    // 阶段 1：收集所有 `.meta`（sourcePath -> meta 绝对路径）。
    std::unordered_map<std::string, std::string> metaFiles;
    auto collectMetas = [&](const fs::path& filePath) {
        if (filePath.extension() != ".meta") return;
        const std::string metaAbs = NormalizePath(filePath.generic_string());
        std::string sourceAbs = metaAbs;
        sourceAbs.resize(sourceAbs.size() - 5);  // 去掉 ".meta"
        auto rel = ToProjectRelativePath(projectRoot_, sourceAbs);
        if (!rel.ok()) {
            errors_.push_back("meta outside project root: " + metaAbs);
            return;
        }
        metaFiles[NormalizePath(rel.value())] = metaAbs;
    };

    try {
        for (auto it = fs::recursive_directory_iterator(assetRoot);
             it != fs::recursive_directory_iterator(); ++it) {
            if (it->is_directory() && IsHiddenEntry(it->path())) {
                // 跳过隐藏目录（不递归）。
                it.disable_recursion_pending();
                continue;
            }
            if (it->is_regular_file()) collectMetas(it->path());
        }
    } catch (const std::exception& e) {
        return MakeError(ErrorCode::IoError, "asset scan failed: " + std::string(e.what()),
                         assetRoot);
    }

    std::unordered_set<AssetId> usedIds;
    auto addMeta = [&](AssetMeta meta) {
        if (!meta.IsValid()) return;
        if (usedIds.contains(meta.id)) {
            errors_.push_back("duplicate asset id " + ToHexId(meta.id) +
                              " for " + meta.sourcePath);
            return;
        }
        usedIds.insert(meta.id);
        byId_[meta.id] = assets_.size();
        byPath_[meta.sourcePath] = assets_.size();
        assets_.push_back(std::move(meta));
    };

    // 阶段 2：扫描源文件，缺 `.meta` 时按需生成。
    try {
        for (auto it = fs::recursive_directory_iterator(assetRoot);
             it != fs::recursive_directory_iterator(); ++it) {
            if (it->is_directory() && IsHiddenEntry(it->path())) {
                it.disable_recursion_pending();
                continue;
            }
            if (!it->is_regular_file()) continue;

            const fs::path filePath = it->path();
            const std::string ext = GetExtensionLower(filePath.generic_string());
            if (ext == ".meta" || !IsSupportedAssetExtension(ext)) continue;

            auto rel = ToProjectRelativePath(projectRoot_, filePath.generic_string());
            if (!rel.ok()) {
                errors_.push_back("source outside project root: " + filePath.generic_string());
                continue;
            }
            const std::string sourcePath = NormalizePath(rel.value());

            const auto metaIt = metaFiles.find(sourcePath);
            AssetMeta meta;
            if (metaIt != metaFiles.end()) {
                auto read = ReadMeta(metaIt->second, sourcePath);
                if (!read.ok()) {
                    errors_.push_back(read.error().message + ": " + read.error().context);
                    continue;
                }
                meta = std::move(read.value());
                meta.sourcePath = sourcePath;
                meta.missing = false;
                metaFiles.erase(metaIt);
            } else {
                meta = CreateMeta(sourcePath, ClassifyAssetExtension(ext));
                if (auto written = WriteMeta(meta); !written.ok()) {
                    errors_.push_back(written.error().message + ": " + written.error().context);
                }
                meta.missing = false;
            }
            addMeta(std::move(meta));
        }
    } catch (const std::exception& e) {
        return MakeError(ErrorCode::IoError, "asset scan failed: " + std::string(e.what()),
                         assetRoot);
    }

    // 阶段 3：只有 `.meta`、源文件已删除的资源 → missing（ID 保留）。
    for (const auto& [sourcePath, metaAbs] : metaFiles) {
        auto read = ReadMeta(metaAbs, sourcePath);
        if (!read.ok()) {
            errors_.push_back(read.error().message + ": " + read.error().context);
            continue;
        }
        AssetMeta meta = std::move(read.value());
        meta.missing = true;
        addMeta(std::move(meta));
    }

    std::sort(assets_.begin(), assets_.end(), [](const AssetMeta& a, const AssetMeta& b) {
        return a.sourcePath < b.sourcePath;
    });

    // 排序后重建索引。
    byId_.clear();
    byPath_.clear();
    for (std::size_t i = 0; i < assets_.size(); ++i) {
        byId_[assets_[i].id] = i;
        byPath_[assets_[i].sourcePath] = i;
    }

    ++generation_;
    STRINGRA_LOG_INFO("asset", "asset scan: {} assets, {} errors in {}",
                assets_.size(), errors_.size(), assetRoot);
    return {};
}

std::string AssetDatabase::MakeUniqueImportPath(std::string_view fileName) const {
    const std::string directory = JoinPath(AssetRootDirectory(), "Imported");
    fs::create_directories(directory);

    fs::path name(fileName);
    fs::path candidate = fs::path(directory) / name;
    if (!fs::exists(candidate)) return NormalizePath(candidate.generic_string());

    const std::string stem = name.stem().string();
    const std::string ext  = name.extension().string();
    for (int i = 1; i < 10000; ++i) {
        candidate = fs::path(directory) / (stem + "_" + std::to_string(i) + ext);
        if (!fs::exists(candidate)) return NormalizePath(candidate.generic_string());
    }
    return NormalizePath(candidate.generic_string());
}

Result<AssetMeta> AssetDatabase::ImportFile(std::string_view absolutePath) {
    const std::string sourceAbs = NormalizePath(std::string(absolutePath));
    if (sourceAbs.empty() || !IsAbsolutePath(sourceAbs)) {
        return MakeError(ErrorCode::InvalidArgument, "import path must be absolute", sourceAbs);
    }
    if (!fs::exists(sourceAbs) || !fs::is_regular_file(sourceAbs)) {
        return MakeError(ErrorCode::NotFound, "source file does not exist", sourceAbs);
    }

    const std::string ext  = GetExtensionLower(sourceAbs);
    const AssetType    type = ClassifyAssetExtension(ext);
    if (type == AssetType::Unknown) {
        return MakeError(ErrorCode::Unsupported,
                         "unsupported asset extension: " + ext, sourceAbs);
    }

    std::string targetAbs;
    if (IsPathInside(AssetRootDirectory(), sourceAbs)) {
        targetAbs = sourceAbs;
    } else {
        targetAbs = MakeUniqueImportPath(GetFileName(sourceAbs));
        try {
            const fs::path target(targetAbs);
            fs::create_directories(target.parent_path());
            if (!fs::copy_file(fs::path(sourceAbs), target, fs::copy_options::none)) {
                return MakeError(ErrorCode::IoError,
                                 "cannot copy asset into project", targetAbs);
            }
        } catch (const std::exception& e) {
            return MakeError(ErrorCode::IoError,
                             "cannot copy asset into project: " + std::string(e.what()),
                             targetAbs);
        }
        STRINGRA_LOG_INFO("asset", "copied '{}' -> '{}'", sourceAbs, targetAbs);
    }

    auto rel = ToProjectRelativePath(projectRoot_, targetAbs);
    if (!rel.ok()) {
        return MakeError(ErrorCode::InvalidArgument,
                         "imported file is outside project root", targetAbs);
    }
    const std::string sourcePath = NormalizePath(rel.value());

    // 已有 meta：复用 ID，仅刷新哈希。
    const std::string metaPath = MetaPathFor(sourcePath);
    if (!metaPath.empty() && fs::exists(metaPath)) {
        auto read = ReadMeta(metaPath, sourcePath);
        if (read.ok()) {
            AssetMeta meta = std::move(read.value());
            meta.missing    = false;
            meta.sourceHash = ComputeSourceHash(targetAbs);
            (void)WriteMeta(meta);
            if (const auto it = byId_.find(meta.id); it != byId_.end()) {
                assets_[it->second] = meta;
            } else {
                byId_[meta.id] = assets_.size();
                byPath_[meta.sourcePath] = assets_.size();
                assets_.push_back(meta);
            }
            return meta;
        }
        errors_.push_back(read.error().message + ": " + read.error().context);
    }

    AssetMeta meta = CreateMeta(sourcePath, type);
    meta.missing = false;
    auto written = WriteMeta(meta);
    if (!written.ok()) {
        return written.error();
    }

    byId_[meta.id] = assets_.size();
    byPath_[meta.sourcePath] = assets_.size();
    assets_.push_back(meta);
    STRINGRA_LOG_INFO("asset", "imported '{}' as {} ({})", meta.sourcePath,
                ToString(meta.type), ToHexId(meta.id));
    return meta;
}

void AssetDatabase::MarkImported(AssetId id) {
    const auto it = byId_.find(id);
    if (it == byId_.end()) return;
    AssetMeta& meta = assets_[it->second];
    auto abs = AbsolutePath(meta);
    if (abs.ok()) {
        meta.sourceHash = ComputeSourceHash(abs.value());
        meta.missing    = false;
        (void)WriteMeta(meta);
    }
}

} // namespace stringra
