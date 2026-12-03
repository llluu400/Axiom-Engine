#include "stringra/editor_core/Project.h"

#include "stringra/core/Path.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>

namespace stringra::editor {

namespace {

std::string g_configDirectoryOverride;

stringra::Result<std::string> ReadTextFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return stringra::MakeError(stringra::ErrorCode::NotFound,
                             "cannot open file: " + path, "Project");
    }
    std::string text((std::istreambuf_iterator<char>(in)),
                     std::istreambuf_iterator<char>());
    return text;
}

std::string EnvironmentValue(const char* name) {
    const char* value = std::getenv(name);
    return value == nullptr ? std::string() : std::string(value);
}

} // namespace

namespace paths {

std::string ConfigDirectory() {
    if (!g_configDirectoryOverride.empty()) return g_configDirectoryOverride;
    if (const std::string override = EnvironmentValue("STRINGRA_EDITOR_CONFIG_DIR"); !override.empty()) {
        return override;
    }
#if defined(_WIN32)
    if (const std::string localAppData = EnvironmentValue("LOCALAPPDATA"); !localAppData.empty()) {
        return stringra::JoinPath(localAppData, "Stringra");
    }
#else
    if (const std::string xdg = EnvironmentValue("XDG_CONFIG_HOME"); !xdg.empty()) {
        return stringra::JoinPath(xdg, "stringra");
    }
    if (const std::string home = EnvironmentValue("HOME"); !home.empty()) {
        return stringra::JoinPath(home, ".config/stringra");
    }
#endif
    return ".";
}

std::string LayoutIniPath() {
    if (const std::string override = EnvironmentValue("STRINGRA_EDITOR_INI"); !override.empty()) {
        return override;
    }
    return stringra::JoinPath(ConfigDirectory(), "editor_layout.ini");
}

void SetConfigDirectory(std::string directory) {
    g_configDirectoryOverride = std::move(directory);
}

std::string LogsDirectory() { return stringra::JoinPath(ConfigDirectory(), "Logs"); }

} // namespace paths

stringra::Result<Project> Project::Load(std::string_view filePath) {
    const std::string path = stringra::NormalizePath(filePath);
    auto textResult = ReadTextFile(path);
    if (!textResult) return textResult.error();

    nlohmann::json root;
    try {
        root = nlohmann::json::parse(textResult.value());
    } catch (const nlohmann::json::exception& e) {
        return stringra::MakeError(stringra::ErrorCode::ParseError,
                             std::string("project json parse failed: ") + e.what(),
                             "Project::Load");
    }

    Project project;
    project.filePath_      = path;
    project.rootDirectory_ = stringra::GetParentPath(path);
    project.name_          = root.value("name", std::string("Untitled"));
    project.defaultScene_  = root.value("defaultScene", std::string());
    return project;
}

stringra::Result<void> Project::Save(std::string_view filePath) const {
    const std::string path = stringra::NormalizePath(filePath);

    nlohmann::json root;
    root["version"]      = 1;
    root["name"]         = name_;
    root["defaultScene"] = defaultScene_;

    std::filesystem::create_directories(std::filesystem::path(stringra::GetParentPath(path)));
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        return stringra::MakeError(stringra::ErrorCode::IoError,
                             "cannot write project file: " + path, "Project::Save");
    }
    out << root.dump(2) << '\n';
    if (!out) {
        return stringra::MakeError(stringra::ErrorCode::IoError,
                             "write failed: " + path, "Project::Save");
    }
    return {};
}

stringra::Result<std::string> Project::Resolve(std::string_view relativePath) const {
    return stringra::ResolveProjectPath(rootDirectory_, relativePath);
}

std::string RecentProjectsFilePath() {
    return stringra::JoinPath(paths::ConfigDirectory(), "recent_projects.json");
}

std::vector<std::string> LoadRecentProjects() {
    const std::string path = RecentProjectsFilePath();
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};

    std::vector<std::string> result;
    try {
        const nlohmann::json root = nlohmann::json::parse(in);
        if (root.contains("projects") && root["projects"].is_array()) {
            for (const auto& item : root["projects"]) {
                if (item.is_string()) result.push_back(item.get<std::string>());
            }
        }
    } catch (const nlohmann::json::exception&) {
        return {};
    }
    return result;
}

stringra::Result<void> PushRecentProject(std::string_view projectFilePath) {
    const std::string path = stringra::NormalizePath(projectFilePath);
    auto recent = LoadRecentProjects();

    recent.erase(std::remove(recent.begin(), recent.end(), path), recent.end());
    recent.insert(recent.begin(), path);
    if (recent.size() > 8) recent.resize(8);

    nlohmann::json root;
    root["version"]  = 1;
    root["projects"] = recent;

    const std::string target = RecentProjectsFilePath();
    std::filesystem::create_directories(std::filesystem::path(stringra::GetParentPath(target)));
    std::ofstream out(target, std::ios::binary | std::ios::trunc);
    if (!out) {
        return stringra::MakeError(stringra::ErrorCode::IoError,
                             "cannot write recent projects: " + target, "Project");
    }
    out << root.dump(2) << '\n';
    return {};
}

} // namespace stringra::editor
