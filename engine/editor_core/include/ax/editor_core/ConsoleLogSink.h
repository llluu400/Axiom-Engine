#pragma once

#include "ax/core/Log.h"

#include <cstddef>
#include <deque>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace ax::editor {

// 编辑器 Console 的日志收集器：实现 ax::ILogSink，线程安全。
// 环形缓冲固定上限，避免长时间运行内存膨胀。
class ConsoleLogSink final : public ax::ILogSink {
public:
    static constexpr std::size_t kMaxEntries = 5000;

    void Write(const ax::LogEntry& entry) override;

    // 全部日志快照（按时间顺序）
    [[nodiscard]] std::vector<ax::LogEntry> Snapshot() const;

    // 应用级别/分类过滤后的快照
    [[nodiscard]] std::vector<ax::LogEntry> SnapshotFiltered() const;

    void Clear();

    void SetLevelFilter(ax::LogLevel minLevel);
    void SetCategoryFilter(std::string category);   // 空 = 全部

    [[nodiscard]] ax::LogLevel LevelFilter() const;
    [[nodiscard]] std::string  CategoryFilter() const;

    // 每次内容变化 +1，UI 可据此跳过重建。
    [[nodiscard]] std::uint64_t Version() const;

private:
    [[nodiscard]] bool PassesFilter(const ax::LogEntry& entry) const;

    mutable std::mutex        mutex_;
    std::deque<ax::LogEntry>  entries_;
    ax::LogLevel              minLevel_ = ax::LogLevel::Trace;
    std::string               category_;
    std::uint64_t             version_ = 0;
};

} // namespace ax::editor
