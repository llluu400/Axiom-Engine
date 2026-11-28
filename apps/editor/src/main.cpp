#include "EditorApp.h"

#include "ax/core/Log.h"
#include "ax/core/Path.h"
#include "ax/editor_core/Project.h"
#include "ax/platform/FatalError.h"
#include "ax/platform/Platform.h"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>

namespace {

ax::LogLevel ParseLogLevel(std::string_view text, bool& ok) {
    ok = true;
    if (text == "trace") return ax::LogLevel::Trace;
    if (text == "debug") return ax::LogLevel::Debug;
    if (text == "info")  return ax::LogLevel::Info;
    if (text == "warn")  return ax::LogLevel::Warn;
    if (text == "error") return ax::LogLevel::Error;
    ok = false;
    return ax::LogLevel::Info;
}

void PrintUsage() {
    std::printf(
        "Axiom Editor (M4)\n"
        "Usage: axiom_editor [--project path/to/x.axproject.json]\n"
        "                    [--scene scenes/main.axscene.json]\n"
        "                    [--frames N] [--log-level trace|debug|info|warn|error]\n"
        "                    [--warp] [--no-debug-layer] [--portable]\n");
}

} // namespace

int main(int argc, char** argv) {
    ax::editor::EditorOptions options;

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

    if (const char* warp = std::getenv("AX_D3D11_WARP");
        warp != nullptr && (*warp == '1' || *warp == 't')) {
        options.preferWarp = true;
    }

    const std::string exeDir = ax::GetExecutableDirectory();
    if (options.portable) {
        ax::editor::paths::SetConfigDirectory(
            ax::JoinPath(exeDir.empty() ? "." : exeDir, "AxiomData"));
    }
    ax::LogConfig logConfig;
    logConfig.level      = options.logLevel;
    logConfig.directory  = ax::editor::paths::LogsDirectory();
    logConfig.baseName   = "editor";
    logConfig.toFile     = true;
    logConfig.toStdout   = true;
    ax::Log::Initialize(logConfig);

    AX_LOG_INFO("editor", "Axiom editor starting (M4)");

    // A4：初始化失败时给出用户可见提示（--frames 冒烟不弹窗，避免 CI 阻塞）。
    const bool automation = options.maxFrames > 0;

    int exitCode = 0;
    {
        ax::editor::EditorApp app(std::move(options));
        exitCode = app.Run();
    }

    if (exitCode != 0 && !automation && std::getenv("AX_NO_ERROR_DIALOG") == nullptr) {
        ax::ShowFatalError("Axiom Editor",
            fmt::format("编辑器启动失败（退出码 {}）。\n\n日志目录：\n{}\n\n"
                        "常见原因：显卡驱动不支持 D3D11、配置目录不可写。",
                        exitCode, ax::editor::paths::LogsDirectory()));
    }

    ax::Log::Flush();
    ax::Log::Shutdown();
    return exitCode;
}
