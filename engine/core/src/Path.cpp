#include "stringra/core/Path.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <string>

namespace {

std::string ToLowerAscii(std::string_view text) {
    std::string result(text);
    std::transform(result.begin(), result.end(), result.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return result;
}

bool EqualsPath(std::string_view a, std::string_view b) {
#if defined(_WIN32)
    return ToLowerAscii(a) == ToLowerAscii(b);
#else
    return a == b;
#endif
}

bool HasPrefixPath(std::string_view path, std::string_view prefix) {
#if defined(_WIN32)
    return ToLowerAscii(path).rfind(ToLowerAscii(prefix), 0) == 0;
#else
    return path.rfind(prefix, 0) == 0;
#endif
}

} // namespace

namespace stringra {

std::string NormalizePath(std::string_view path) {
    if (path.empty()) {
        return {};
    }

    std::string replaced(path);
    std::replace(replaced.begin(), replaced.end(), '\\', '/');

    std::filesystem::path p(replaced);
    std::string result = p.lexically_normal().generic_string();

    // 去掉 lexically_normal 可能保留的尾部 '/'（根路径与 Windows 盘符除外）。
    while (result.size() > 1 && result.back() == '/' &&
           !(result.size() == 3 && result[1] == ':')) {
        result.pop_back();
    }
    return result;
}

bool IsAbsolutePath(std::string_view path) {
    if (path.empty()) {
        return false;
    }
    if (path.front() == '/' || path.front() == '\\') {
        return true;
    }
    // Windows 盘符（在 Linux 校验环境也按绝对路径处理，便于跨平台单测）。
    if (path.size() >= 2 && std::isalpha(static_cast<unsigned char>(path[0])) && path[1] == ':') {
        return true;
    }
    return false;
}

std::string JoinPath(std::string_view left, std::string_view right) {
    if (left.empty()) {
        return NormalizePath(right);
    }
    if (right.empty()) {
        return NormalizePath(left);
    }
    std::filesystem::path joined = std::filesystem::path(left) / std::filesystem::path(right);
    return NormalizePath(joined.generic_string());
}

std::string GetParentPath(std::string_view path) {
    return std::filesystem::path(path).parent_path().generic_string();
}

std::string GetFileName(std::string_view path) {
    return std::filesystem::path(path).filename().generic_string();
}

std::string GetFileStem(std::string_view path) {
    return std::filesystem::path(path).stem().generic_string();
}

std::string GetExtensionLower(std::string_view path) {
    return ToLowerAscii(std::filesystem::path(path).extension().generic_string());
}

bool IsPathInside(std::string_view root, std::string_view candidate) {
    const std::string normalizedRoot = NormalizePath(root);
    const std::string normalizedCandidate = NormalizePath(candidate);

    if (normalizedRoot.empty() || normalizedCandidate.empty()) {
        return false;
    }
    if (EqualsPath(normalizedRoot, normalizedCandidate)) {
        return true;
    }

    const std::string prefix = normalizedRoot == "/" ? "/" : normalizedRoot + "/";
    if (!HasPrefixPath(normalizedCandidate, prefix)) {
        return false;
    }
    return true;
}

Result<std::string> ResolveProjectPath(std::string_view projectRoot,
                                       std::string_view relativePath) {
    if (relativePath.empty()) {
        return MakeError(ErrorCode::InvalidArgument, "project-relative path is empty");
    }
    if (IsAbsolutePath(relativePath)) {
        return MakeError(ErrorCode::InvalidArgument,
                         "project-relative path must not be absolute",
                         std::string(relativePath));
    }

    const std::string root = NormalizePath(projectRoot);
    if (root.empty()) {
        return MakeError(ErrorCode::InvalidArgument, "project root is empty");
    }

    const std::string relative = NormalizePath(relativePath);
    if (relative == ".." || relative.rfind("../", 0) == 0) {
        return MakeError(ErrorCode::InvalidArgument,
                         "project-relative path escapes the project root",
                         std::string(relativePath));
    }
    if (relative == ".") {
        return MakeError(ErrorCode::InvalidArgument, "path resolves to project root");
    }

    const std::string resolved = NormalizePath(JoinPath(root, relative));
    if (!IsPathInside(root, resolved)) {
        return MakeError(ErrorCode::InvalidArgument,
                         "resolved path escapes the project root", resolved);
    }

    return resolved;
}

Result<std::string> ToProjectRelativePath(std::string_view projectRoot,
                                          std::string_view absolutePath) {
    const std::string root = NormalizePath(projectRoot);
    const std::string absolute = NormalizePath(absolutePath);

    if (root.empty() || absolute.empty()) {
        return MakeError(ErrorCode::InvalidArgument, "root or path is empty");
    }
    if (!IsPathInside(root, absolute)) {
        return MakeError(ErrorCode::InvalidArgument,
                         "path is outside the project root", absolute);
    }
    if (EqualsPath(root, absolute)) {
        return std::string{};
    }

    if (absolute.size() <= root.size()) {
        return MakeError(ErrorCode::InvalidArgument, "cannot compute relative path", absolute);
    }

    std::string relative = absolute.substr(root.size());
    while (!relative.empty() && relative.front() == '/') {
        relative.erase(relative.begin());
    }
    return relative;
}

} // namespace stringra
