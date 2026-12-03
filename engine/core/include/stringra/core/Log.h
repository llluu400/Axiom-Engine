#pragma once

#include "stringra/core/Types.h"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

// 使用 spdlog 自带的 fmt 头做 {} 格式化；这是 NFR-06 登记的唯一第三方头文件例外。
#include <spdlog/fmt/fmt.h>

namespace stringra {

enum class LogLevel : std::int8_t {
    Trace = 0,
    Debug = 1,
    Info = 2,
    Warn = 3,
    Error = 4,
    Critical = 5,
    Off = 6,
};

struct LogEntry {
    LogLevel level = LogLevel::Info;
    std::string category;
    std::string message;
    std::int64_t timestampMs = 0;
};

// 编辑器 Console（M4）通过该接口接收日志，不必让 core 依赖 UI。
class ILogSink {
public:
    virtual ~ILogSink() = default;
    virtual void Write(const LogEntry& entry) = 0;
};

struct LogConfig {
    LogLevel level = LogLevel::Info;
    std::string directory;             // 空 => 当前工作目录/Logs
    std::string baseName = "stringra";    // 日志文件名前缀
    bool toFile = true;
    bool toDebugger = true;            // Windows: OutputDebugString
    bool toStdout = false;             // CI / 命令行调试
};

class Log {
public:
    Log() = delete;

    static void Initialize(const LogConfig& config);
    static void Shutdown();

    [[nodiscard]] static bool IsInitialized() noexcept;
    [[nodiscard]] static LogLevel GetLevel() noexcept;
    static void SetLevel(LogLevel level);

    static void AddSink(const std::shared_ptr<ILogSink>& sink);
    static void Flush();

    // 供模块宿主等无格式化能力的位置直接写已格式化文本。
    static void Write(LogLevel level, std::string_view category, std::string_view message);

    [[nodiscard]] static std::string_view GetLogFilePath() noexcept;
};

namespace detail {

template <typename... Args>
void LogFormatted(LogLevel level,
                  std::string_view category,
                  fmt::format_string<Args...> format,
                  Args&&... args) {
    if (static_cast<std::int8_t>(level) < static_cast<std::int8_t>(Log::GetLevel())) {
        return;
    }
    Log::Write(level, category,
               fmt::format(format, std::forward<Args>(args)...));
}

} // namespace detail

} // namespace stringra

#define STRINGRA_LOG_TRACE(category, ...) \
    ::stringra::detail::LogFormatted(::stringra::LogLevel::Trace, category, __VA_ARGS__)
#define STRINGRA_LOG_DEBUG(category, ...) \
    ::stringra::detail::LogFormatted(::stringra::LogLevel::Debug, category, __VA_ARGS__)
#define STRINGRA_LOG_INFO(category, ...) \
    ::stringra::detail::LogFormatted(::stringra::LogLevel::Info, category, __VA_ARGS__)
#define STRINGRA_LOG_WARN(category, ...) \
    ::stringra::detail::LogFormatted(::stringra::LogLevel::Warn, category, __VA_ARGS__)
#define STRINGRA_LOG_ERROR(category, ...) \
    ::stringra::detail::LogFormatted(::stringra::LogLevel::Error, category, __VA_ARGS__)
#define STRINGRA_LOG_CRITICAL(category, ...) \
    ::stringra::detail::LogFormatted(::stringra::LogLevel::Critical, category, __VA_ARGS__)
