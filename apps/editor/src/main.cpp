#include "EditorApp.h"

#include "stringra/core/Log.h"
#include "stringra/core/Path.h"
#include "stringra/editor_core/Project.h"
#include "stringra/platform/FatalError.h"
#include "stringra/platform/Platform.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>

namespace {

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
        "Stringra Editor (M4)\n"
        "Usage: stringra_editor [--project path/to/x.sgrproject.json]\n"
        "                    [--scene scenes/main.sgrscene.json]\n"
        "                    [--frames N] [--log-level trace|debug|info|warn|error]\n"
        "                    [--warp] [--no-debug-layer] [--portable]\n");
}

} // namespace

int main(int argc, char** argv) {
    stringra::editor::EditorOptions options;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--project") {
            if (i + 1 >= argc) { PrintUsage(); return 2; }
            options.projectPath = argv[++i];
        } else if (arg == "--scene") {
            if (i + 1 >= argc) { PrintUsage(); return 2; }
            options.scenePath = argv[++i];
        } else if (arg == "--frames") {
            if (i + 1 >= argc) { PrintUsage(); return 2; }
            options.maxFrames = std::atoi(argv[++i]);
        } else if (arg == "--log-level") {
            if (i + 1 >= argc) { PrintUsage(); return 2; }
            bool ok = false;
            options.logLevel = ParseLogLevel(argv[++i], ok);
            if (!ok) {
                std::fprintf(stderr, "invalid log level: %s\n", argv[i]);
                return 2;
            }
        } else if (arg == "--warp") {
            options.preferWarp = true;
        } else if (arg == "--no-debug-layer") {
            options.enableDebugLayer = false;
        } else if (arg == "--portable") {
            options.portable = true;
        } else if (arg == "--help" || arg == "-h") {
            PrintUsage();
            return 0;
        } else {
            std::fprintf(stderr, "unknown argument: %s\n", argv[i]);
            PrintUsage();
            return 2;
        }
    }

    if (const char* warp = std::getenv("STRINGRA_D3D11_WARP");
        warp != nullptr && (*warp == '1' || *warp == 't')) {
        options.preferWarp = true;
    }

    const std::string exeDir = stringra::GetExecutableDirectory();
    if (options.portable) {
        stringra::editor::paths::SetConfigDirectory(
            stringra::JoinPath(exeDir.empty() ? "." : exeDir, "StringraData"));
    }
    stringra::LogConfig logConfig;
    logConfig.level      = options.logLevel;
    logConfig.directory  = stringra::editor::paths::LogsDirectory();
    logConfig.baseName   = "editor";
    logConfig.toFile     = true;
    logConfig.toStdout   = true;
    stringra::Log::Initialize(logConfig);

    STRINGRA_LOG_INFO("editor", "Stringra editor starting (M4)");

    // --frames 为自动化运行，不应弹窗阻塞 CI。
    const int maxFrames = options.maxFrames;

    int exitCode = 0;
    {
        stringra::editor::EditorApp app(std::move(options));
        exitCode = app.Run();
    }

    stringra::Log::Flush();
    if (exitCode != 0 && maxFrames == 0) {
        stringra::ShowFatalError(
            "Stringra Editor",
            "Editor exited with code " + std::to_string(exitCode) +
                ".\nLogs: " + stringra::editor::paths::LogsDirectory());
    }
    stringra::Log::Shutdown();
    return exitCode;
}
