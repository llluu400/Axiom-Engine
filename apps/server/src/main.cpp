// StringraServer（M9）：无窗口专用服务器。
// 用法：
//   stringra_server [--scene scenes/main.sgrscene.json] [--port 7777]
//                [--address 0.0.0.0] [--latency 0] [--loss 0]
//                [--frames N] [--duration S] [--log-level level]

#include "stringra/core/Log.h"
#include "stringra/core/Path.h"
#include "stringra/net/NetworkRuntime.h"
#include "stringra/scene/Serialization.h"
#include "stringra/scene/World.h"

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>
#include <thread>

namespace {

std::atomic<bool> g_running{true};

void HandleSignal(int /*signal*/) { g_running = false; }

stringra::LogLevel ParseLogLevel(std::string_view text, bool& ok) {
    ok = true;
    if (text == "trace") return stringra::LogLevel::Trace;
    if (text == "debug") return stringra::LogLevel::Debug;
    if (text == "info")  return stringra::LogLevel::Info;
    if (text == "warn")  return stringra::LogLevel::Warn;
    if (text == "error") return stringra::LogLevel::Error;
    ok = false;
    return stringra::LogLevel::Info;
}

void PrintUsage() {
    std::printf(
        "StringraServer (M9)\n"
        "Usage: stringra_server [--scene path/to/scene.sgrscene.json]\n"
        "                    [--port 7777] [--address 0.0.0.0]\n"
        "                    [--latency MS] [--loss PERCENT]\n"
        "                    [--frames N] [--duration SECONDS]\n"
        "                    [--log-level trace|debug|info|warn|error] [--portable]\n");
}

} // namespace

int main(int argc, char** argv) {
    std::string  scenePath;
    std::string  address = "0.0.0.0";
    std::uint16_t port = static_cast<std::uint16_t>(stringra::net::kDefaultPort);
    std::uint32_t latencyMs = 0;
    float         lossPercent = 0.0f;
    int           maxFrames = 0;
    double        durationSeconds = 0.0;
    stringra::LogLevel  logLevel = stringra::LogLevel::Info;
    bool          portable = false;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--scene") {
            if (i + 1 >= argc) { PrintUsage(); return 2; }
            scenePath = argv[++i];
        } else if (arg == "--port") {
            if (i + 1 >= argc) { PrintUsage(); return 2; }
            port = static_cast<std::uint16_t>(std::atoi(argv[++i]));
        } else if (arg == "--address") {
            if (i + 1 >= argc) { PrintUsage(); return 2; }
            address = argv[++i];
        } else if (arg == "--latency") {
            if (i + 1 >= argc) { PrintUsage(); return 2; }
            latencyMs = static_cast<std::uint32_t>(std::atoi(argv[++i]));
        } else if (arg == "--loss") {
            if (i + 1 >= argc) { PrintUsage(); return 2; }
            lossPercent = static_cast<float>(std::atof(argv[++i]));
        } else if (arg == "--frames") {
            if (i + 1 >= argc) { PrintUsage(); return 2; }
            maxFrames = std::atoi(argv[++i]);
        } else if (arg == "--duration") {
            if (i + 1 >= argc) { PrintUsage(); return 2; }
            durationSeconds = std::atof(argv[++i]);
        } else if (arg == "--log-level") {
            if (i + 1 >= argc) { PrintUsage(); return 2; }
            bool ok = false;
            logLevel = ParseLogLevel(argv[++i], ok);
            if (!ok) {
                std::fprintf(stderr, "invalid log level: %s\n", argv[i]);
                return 2;
            }
        } else if (arg == "--portable") {
            portable = true;
        } else if (arg == "--help" || arg == "-h") {
            PrintUsage();
            return 0;
        } else {
            std::fprintf(stderr, "unknown argument: %s\n", argv[i]);
            PrintUsage();
            return 2;
        }
    }

    std::error_code fsError;
    const std::filesystem::path exePath = std::filesystem::absolute(argv[0], fsError);
    const std::string exeDir = exePath.parent_path().string();
    std::string logDirectory =
        stringra::JoinPath(exeDir.empty() ? "." : exeDir, "StringraData/Logs");
    if (!portable) {
#if defined(_WIN32)
        if (const char* localAppData = std::getenv("LOCALAPPDATA");
            localAppData != nullptr && *localAppData != '\0') {
            logDirectory = stringra::JoinPath(stringra::JoinPath(localAppData, "Stringra"), "Logs");
        }
#else
        if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg != nullptr && *xdg != '\0') {
            logDirectory = stringra::JoinPath(stringra::JoinPath(xdg, "stringra"), "Logs");
        } else if (const char* home = std::getenv("HOME");
                   home != nullptr && *home != '\0') {
            logDirectory = stringra::JoinPath(stringra::JoinPath(home, ".config/stringra"), "Logs");
        }
#endif
    }
    stringra::LogConfig logConfig;
    logConfig.level    = logLevel;
    logConfig.directory = logDirectory;
    logConfig.baseName = "stringra_server";
    logConfig.toFile   = true;
    logConfig.toStdout = true;
    stringra::Log::Initialize(logConfig);

    std::signal(SIGINT, HandleSignal);
    std::signal(SIGTERM, HandleSignal);

    stringra::scene::World world;
    if (!scenePath.empty()) {
        const auto result = stringra::scene::LoadScene(world, scenePath);
        if (!result.ok()) {
            STRINGRA_LOG_ERROR("server", "failed to load scene {}: {}", scenePath,
                         result.error().message);
            stringra::Log::Shutdown();
            return 2;
        }
        STRINGRA_LOG_INFO("server", "scene loaded: {} ({} entities)", scenePath, world.EntityCount());
    } else {
        STRINGRA_LOG_INFO("server", "no --scene given; starting with an empty world");
    }

    stringra::net::NetworkConfig config;
    config.address    = address;
    config.port       = port;
    config.simulation.latencyMs  = latencyMs;
    config.simulation.packetLoss = lossPercent / 100.0f;

    stringra::net::NetworkRuntime runtime;
    if (!runtime.StartServer(world, config)) {
        STRINGRA_LOG_ERROR("server", "failed to start server on {}:{}: {}", address, port,
                     runtime.LastError());
        stringra::Log::Shutdown();
        return 3;
    }
    STRINGRA_LOG_INFO("server", "StringraServer listening on {}:{} (protocol {})", address,
                config.port, stringra::net::kProtocolVersion);

    using Clock = std::chrono::steady_clock;
    const auto startedAt = Clock::now();
    auto lastStatsAt = startedAt;
    int frame = 0;

    while (g_running) {
        const auto now = Clock::now();
        const double elapsed =
            std::chrono::duration<double>(now - startedAt).count();
        if (durationSeconds > 0.0 && elapsed >= durationSeconds) break;
        if (maxFrames > 0 && frame >= maxFrames) break;

        runtime.Tick(1.0f / 60.0f);
        world.ApplyPending();
        ++frame;

        if (now - lastStatsAt >= std::chrono::seconds(1)) {
            lastStatsAt = now;
            const stringra::net::NetworkStatus status = runtime.Status();
            STRINGRA_LOG_INFO("server",
                        "clients={} rtt={}ms loss={:.1f}% msg_out={} msg_in={} snapshots={}",
                        status.clientCount, status.rttMs, status.packetLossPercent,
                        status.messagesSent, status.messagesReceived, status.snapshotsSent);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }

    STRINGRA_LOG_INFO("server", "shutting down after {} frames", frame);
    runtime.Stop();
    stringra::Log::Flush();
    stringra::Log::Shutdown();
    return 0;
}
