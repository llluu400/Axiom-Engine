#pragma once

#include "stringra/assets/AssetMeta.h"
#include "stringra/core/Result.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace stringra {

// 项目内资源数据库：扫描 `<projectRoot>/assets/`，维护 `.meta` 旁车文件。
// - `.meta` 是 AssetId 的唯一来源；重新扫描不会改变已有 ID。
// - 源文件缺失时保留元数据并标记 missing（供 AC-15 占位与 Console 报错）。
// - 所有路径以项目根为基准，禁止绝对路径与越界 ".."。
class AssetDatabase {
public:
    // projectRoot 为空时使用当前工作目录。
    explicit AssetDatabase(std::string projectRoot = {});

    void SetProjectRoot(std::string projectRoot);

    // 重新扫描资源目录；返回失败仅表示目录不可读。单文件错误记录在 Errors()。
    Result<void> Rescan();

    [[nodiscard]] const std::vector<AssetMeta>& All() const { return assets_; }
    [[nodiscard]] const AssetMeta* Find(AssetId id) const;
    [[nodiscard]] std::optional<AssetId> FindByPath(std::string_view path) const;

    [[nodiscard]] const std::vector<std::string>& Errors() const { return errors_; }

    // 资源根目录绝对路径（<projectRoot>/assets）。
    [[nodiscard]] std::string AssetRootDirectory() const;
    [[nodiscard]] std::string ProjectRootDirectory() const { return projectRoot_; }

    // 项目相对路径 → 绝对路径；拒绝越界。
    [[nodiscard]] Result<std::string> AbsolutePath(const AssetMeta& meta) const;

    // 导入任意外部/内部文件：必要时复制到 assets/Imported/，生成 `.meta`。
    // 返回成功写入的资源元数据（含稳定 ID）。
    [[nodiscard]] Result<AssetMeta> ImportFile(std::string_view absolutePath);

    // 显式刷新单个资源的 sourceHash（导入后调用）。
    void MarkImported(AssetId id);

    // 扫描代次：每次 Rescan 成功自增，供编辑器缓存失效。
    [[nodiscard]] std::uint32_t Generation() const { return generation_; }

private:
    [[nodiscard]] std::string NormalizeSourcePath(std::string_view path) const;
    [[nodiscard]] std::string MetaPathFor(std::string_view sourcePath) const;
    [[nodiscard]] Result<AssetMeta> ReadMeta(std::string_view absoluteMetaPath,
                                             std::string_view sourcePath) const;
    [[nodiscard]] Result<void> WriteMeta(const AssetMeta& meta) const;
    [[nodiscard]] AssetMeta CreateMeta(std::string_view sourcePath, AssetType type) const;
    [[nodiscard]] std::string ComputeSourceHash(std::string_view absolutePath) const;
    [[nodiscard]] std::string MakeUniqueImportPath(std::string_view fileName) const;

    std::string                  projectRoot_;
    std::vector<AssetMeta>       assets_;
    std::unordered_map<AssetId, std::size_t> byId_;
    std::unordered_map<std::string, std::size_t> byPath_;
    std::vector<std::string>     errors_;
    std::uint32_t                generation_ = 0;
};

} // namespace stringra
