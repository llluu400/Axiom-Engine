#pragma once

#include "stringra/core/Result.h"

#include <string>
#include <string_view>

namespace stringra {

// 统一使用 '/' 分隔；不访问文件系统。
[[nodiscard]] std::string NormalizePath(std::string_view path);
[[nodiscard]] bool IsAbsolutePath(std::string_view path);
[[nodiscard]] std::string JoinPath(std::string_view left, std::string_view right);
[[nodiscard]] std::string GetParentPath(std::string_view path);
[[nodiscard]] std::string GetFileName(std::string_view path);
[[nodiscard]] std::string GetFileStem(std::string_view path);
[[nodiscard]] std::string GetExtensionLower(std::string_view path);  // 含点，例如 ".png"

// 把项目相对路径解析为绝对路径；拒绝绝对路径、空路径、以及越过项目根的 ".."。
[[nodiscard]] Result<std::string> ResolveProjectPath(std::string_view projectRoot,
                                                     std::string_view relativePath);

// 把绝对路径转换为项目相对路径；路径不在项目根内则失败。
[[nodiscard]] Result<std::string> ToProjectRelativePath(std::string_view projectRoot,
                                                        std::string_view absolutePath);

[[nodiscard]] bool IsPathInside(std::string_view root, std::string_view candidate);

} // namespace stringra
