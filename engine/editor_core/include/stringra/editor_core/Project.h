#pragma once

#include "stringra/core/Result.h"

#include <string>
#include <string_view>
#include <vector>

namespace stringra::editor {

// 编辑器路径解析：配置目录 / ImGui 布局 ini。
namespace paths {

// STRINGRA_EDITOR_CONFIG_DIR > Windows %LOCALAPPDATA%/Stringra > POSIX $XDG_CONFIG_HOME/stringra
// > $HOME/.config/stringra。都不存在时回退当前工作目录。
[[nodiscard]] std::string ConfigDirectory();

// --portable：覆盖配置目录（通常为 <exeDir>/StringraData），必须在首次使用前调用。
void SetConfigDirectory(std::string directory);

// 日志目录：ConfigDirectory()/Logs。
[[nodiscard]] std::string LogsDirectory();

// STRINGRA_EDITOR_INI 环境变量优先（测试用），否则 ConfigDirectory()/editor_layout.ini。
[[nodiscard]] std::string LayoutIniPath();

} // namespace paths

// 项目文件（.sgrproject.json）。所有资源路径相对项目根。
class Project {
public:
    static constexpr std::string_view kExtension = ".sgrproject.json";

    [[nodiscard]] static stringra::Result<Project> Load(std::string_view filePath);
    [[nodiscard]] stringra::Result<void> Save(std::string_view filePath) const;

    // 项目相对路径 → 绝对路径；拒绝越界（委托 stringra::ResolveProjectPath）。
    [[nodiscard]] stringra::Result<std::string> Resolve(std::string_view relativePath) const;

    [[nodiscard]] const std::string& Name() const { return name_; }
    [[nodiscard]] const std::string& DefaultScene() const { return defaultScene_; }
    [[nodiscard]] std::string RootDirectory() const { return rootDirectory_; }
    [[nodiscard]] std::string FilePath() const { return filePath_; }

    void SetName(std::string name) { name_ = std::move(name); }
    void SetDefaultScene(std::string path) { defaultScene_ = std::move(path); }

private:
    std::string name_ = "Untitled";
    std::string defaultScene_;    // 相对路径，可空
    std::string rootDirectory_;   // 绝对路径，无尾部分隔符
    std::string filePath_;        // .sgrproject.json 绝对路径
};

// 最近项目列表（%CONFIG%/recent_projects.json），最多保留 8 条。
[[nodiscard]] std::string RecentProjectsFilePath();
[[nodiscard]] std::vector<std::string> LoadRecentProjects();
stringra::Result<void> PushRecentProject(std::string_view projectFilePath);

} // namespace stringra::editor
