#include "stringra/core/Log.h"

#include <spdlog/pattern_formatter.h>
#include <spdlog/sinks/base_sink.h>
#include <spdlog/sinks/null_sink.h>
#include <spdlog/sinks/rotating_file_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/spdlog.h>

#if defined(_WIN32)
#include <spdlog/sinks/msvc_sink.h>
#endif

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <map>
#include <mutex>
#include <vector>

namespace {

std::mutex g_mutex;
bool g_initialized = false;
stringra::LogLevel g_level = stringra::LogLevel::Info;
std::string g_logFilePath;
std::vector<std::shared_ptr<spdlog::sinks::sink>> g_sinks;
std::vector<std::shared_ptr<stringra::ILogSink>> g_customSinks;
std::map<std::string, std::shared_ptr<spdlog::logger>> g_loggers;

spdlog::level::level_enum ToSpdlogLevel(stringra::LogLevel level) {
    switch (level) {
    case stringra::LogLevel::Trace: return spdlog::level::trace;
    case stringra::LogLevel::Debug: return spdlog::level::debug;
    case stringra::LogLevel::Info: return spdlog::level::info;
    case stringra::LogLevel::Warn: return spdlog::level::warn;
    case stringra::LogLevel::Error: return spdlog::level::err;
    case stringra::LogLevel::Critical: return spdlog::level::critical;
    case stringra::LogLevel::Off: return spdlog::level::off;
    }
    return spdlog::level::info;
}

stringra::LogLevel ToAxLevel(spdlog::level::level_enum level) {
    switch (level) {
    case spdlog::level::trace: return stringra::LogLevel::Trace;
    case spdlog::level::debug: return stringra::LogLevel::Debug;
    case spdlog::level::info: return stringra::LogLevel::Info;
    case spdlog::level::warn: return stringra::LogLevel::Warn;
    case spdlog::level::err: return stringra::LogLevel::Error;
    case spdlog::level::critical: return stringra::LogLevel::Critical;
    case spdlog::level::off: return stringra::LogLevel::Off;
    default: return stringra::LogLevel::Info;
    }
}

// 把日志转发给引擎外部 sink（M4 编辑器 Console）。sink 内部不得再次写日志。
class SinkBridge final : public spdlog::sinks::base_sink<std::mutex> {
public:
    explicit SinkBridge(std::shared_ptr<stringra::ILogSink> externalSink)
        : custom_(std::move(externalSink)) {}

protected:
    void sink_it_(const spdlog::details::log_msg& msg) override {
        stringra::LogEntry entry;
        entry.level = ToAxLevel(msg.level);
        entry.category.assign(msg.logger_name.begin(), msg.logger_name.end());
        entry.message.assign(msg.payload.begin(), msg.payload.end());
        entry.timestampMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                msg.time.time_since_epoch())
                                .count();
        custom_->Write(entry);
    }

    void flush_() override {}

private:
    std::shared_ptr<stringra::ILogSink> custom_;
};

std::shared_ptr<spdlog::logger> GetLoggerLocked(std::string_view category) {
    const std::string key(category);
    auto it = g_loggers.find(key);
    if (it != g_loggers.end()) {
        return it->second;
    }

    auto logger = std::make_shared<spdlog::logger>(key, g_sinks.begin(), g_sinks.end());
    logger->set_level(ToSpdlogLevel(g_level));
    logger->flush_on(spdlog::level::err);
    logger->set_formatter(std::make_unique<spdlog::pattern_formatter>(
        "%Y-%m-%d %H:%M:%S.%e [%^%l%$] [%n] %v"));
    g_loggers.emplace(key, logger);
    return logger;
}

void ResetLocked() {
    for (auto& entry : g_loggers) {
        entry.second->flush();
    }
    g_loggers.clear();
    g_sinks.clear();
    g_customSinks.clear();
    g_logFilePath.clear();
    g_initialized = false;
}

std::string BuildLogFilePath(const stringra::LogConfig& config) {
    std::filesystem::path directory =
        config.directory.empty() ? std::filesystem::path("Logs") : std::filesystem::path(config.directory);
    std::filesystem::create_directories(directory);

    const auto now = std::chrono::system_clock::now();
    const std::time_t nowTime = std::chrono::system_clock::to_time_t(now);
    std::tm local{};
#if defined(_WIN32)
    localtime_s(&local, &nowTime);
#else
    localtime_r(&nowTime, &local);
#endif

    char stamp[32];
    std::snprintf(stamp, sizeof(stamp), "%04d%02d%02d-%02d%02d%02d",
                  local.tm_year + 1900, local.tm_mon + 1, local.tm_mday,
                  local.tm_hour, local.tm_min, local.tm_sec);

    const std::string fileName = config.baseName + "-" + stamp + ".log";
    return (directory / fileName).generic_string();
}

} // namespace

namespace stringra {

void Log::Initialize(const LogConfig& config) {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_initialized) {
        ResetLocked();
    }

    g_level = config.level;

    if (config.toFile) {
        g_logFilePath = BuildLogFilePath(config);
        g_sinks.push_back(std::make_shared<spdlog::sinks::rotating_file_sink_mt>(
            g_logFilePath, 10 * 1024 * 1024, 3));
    }

#if defined(_WIN32)
    if (config.toDebugger) {
        g_sinks.push_back(std::make_shared<spdlog::sinks::msvc_sink_mt>());
    }
#else
    (void)config.toDebugger;
#endif

    if (config.toStdout) {
        g_sinks.push_back(std::make_shared<spdlog::sinks::stdout_color_sink_mt>());
    }

    if (g_sinks.empty()) {
        g_sinks.push_back(std::make_shared<spdlog::sinks::null_sink_mt>());
    }

    g_initialized = true;

    // 预热一个分类，确保初始化后立刻能看到启动日志。
    GetLoggerLocked("core");
}

void Log::Shutdown() {
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_initialized) {
        return;
    }
    ResetLocked();
    spdlog::shutdown();
}

bool Log::IsInitialized() noexcept {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_initialized;
}

LogLevel Log::GetLevel() noexcept {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_level;
}

void Log::SetLevel(LogLevel level) {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_level = level;
    const auto spdLevel = ToSpdlogLevel(level);
    for (auto& entry : g_loggers) {
        entry.second->set_level(spdLevel);
    }
}

void Log::AddSink(const std::shared_ptr<ILogSink>& sink) {
    if (!sink) {
        return;
    }

    std::lock_guard<std::mutex> lock(g_mutex);
    g_customSinks.push_back(sink);

    auto bridge = std::make_shared<SinkBridge>(sink);
    g_sinks.push_back(bridge);

    for (auto& entry : g_loggers) {
        entry.second->sinks().push_back(bridge);
    }
}

void Log::Flush() {
    std::lock_guard<std::mutex> lock(g_mutex);
    for (auto& entry : g_loggers) {
        entry.second->flush();
    }
    for (auto& sink : g_sinks) {
        sink->flush();
    }
}

void Log::Write(LogLevel level, std::string_view category, std::string_view message) {
    std::lock_guard<std::mutex> lock(g_mutex);

    if (static_cast<std::int8_t>(level) < static_cast<std::int8_t>(g_level)) {
        return;
    }

    if (!g_initialized) {
        std::fprintf(stderr, "[%.*s] %.*s\n",
                     static_cast<int>(category.size()), category.data(),
                     static_cast<int>(message.size()), message.data());
        return;
    }

    auto logger = GetLoggerLocked(category);
    logger->log(ToSpdlogLevel(level), "{}", message);
}

std::string_view Log::GetLogFilePath() noexcept {
    return g_logFilePath;
}

} // namespace stringra
