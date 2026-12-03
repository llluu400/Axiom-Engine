#include "stringra/editor_core/ConsoleLogSink.h"

namespace stringra::editor {

void ConsoleLogSink::Write(const stringra::LogEntry& entry) {
    std::lock_guard<std::mutex> lock(mutex_);
    entries_.push_back(entry);
    while (entries_.size() > kMaxEntries) {
        entries_.pop_front();
    }
    ++version_;
}

std::vector<stringra::LogEntry> ConsoleLogSink::Snapshot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return std::vector<stringra::LogEntry>(entries_.begin(), entries_.end());
}

bool ConsoleLogSink::PassesFilter(const stringra::LogEntry& entry) const {
    if (static_cast<std::int8_t>(entry.level) < static_cast<std::int8_t>(minLevel_)) {
        return false;
    }
    if (!category_.empty() && entry.category != category_) {
        return false;
    }
    return true;
}

std::vector<stringra::LogEntry> ConsoleLogSink::SnapshotFiltered() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<stringra::LogEntry> out;
    out.reserve(entries_.size());
    for (const auto& entry : entries_) {
        if (PassesFilter(entry)) out.push_back(entry);
    }
    return out;
}

void ConsoleLogSink::Clear() {
    std::lock_guard<std::mutex> lock(mutex_);
    entries_.clear();
    ++version_;
}

void ConsoleLogSink::SetLevelFilter(stringra::LogLevel minLevel) {
    std::lock_guard<std::mutex> lock(mutex_);
    minLevel_ = minLevel;
    ++version_;
}

void ConsoleLogSink::SetCategoryFilter(std::string category) {
    std::lock_guard<std::mutex> lock(mutex_);
    category_ = std::move(category);
    ++version_;
}

stringra::LogLevel ConsoleLogSink::LevelFilter() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return minLevel_;
}

std::string ConsoleLogSink::CategoryFilter() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return category_;
}

std::uint64_t ConsoleLogSink::Version() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return version_;
}

} // namespace stringra::editor
