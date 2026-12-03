#include "stringra/assets/AssetDatabase.h"
#include "stringra/core/Log.h"
#include "stringra/core/Path.h"
#include "stringra/core/Time.h"
#include "stringra/editor_core/GpuResourceCache.h"
#include "stringra/editor_core/Picking.h"
#include "stringra/editor_core/PieController.h"
#include "stringra/editor_core/Project.h"
#include "stringra/editor_core/SceneDraw.h"
#include "stringra/platform/FatalError.h"
#include "stringra/platform/Input.h"
#include "stringra/platform/Platform.h"
#include "stringra/platform/Window.h"
#include "stringra/render/Camera.h"
#include "stringra/render/SceneRenderer.h"
#include "stringra/render_d3d11/D3D11Device.h"
#include "stringra/render_d3d11/EmbeddedShaders.h"
#include "stringra/scene/Serialization.h"
#include "stringra/scene/World.h"
#include "stringra/scene/components/CameraComponent.h"
#include "stringra/scene/components/TransformComponent.h"

#if defined(STRINGRA_NET_AVAILABLE)
#include "stringra/net/NetworkRuntime.h"
#endif

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

namespace {

struct PlayerOptions {
    std::string projectPath;          // .sgrproj / .sgrproject.json（必填）
    std::string scenePath;            // 可选覆盖（相对项目根或绝对）
    int         maxFrames = 0;        // >0 时按帧退出（CI 冒烟）
    double      durationSeconds = 0.0; // >0 时按秒退出（AC-25 的 5 秒基线）
    stringra::LogLevel logLevel = stringra::LogLevel::Info;
    bool        enableDebugLayer = false;
    bool        preferWarp = false;
    bool        nullAudio = false;    // CI/无声卡环境
    bool        portable = false;     // --portable：配置/日志写到 exe 目录
    // M9：网络角色（二者最多设置一个）。
    std::string netHost;               // --net-host [addr:]port
    std::string netConnect;            // --net-connect host[:port]
    unsigned    netLatencyMs = 0;
    float       netLossPercent = 0.0f;
};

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
        "Stringra Player (M8)\n"
        "Usage: stringra_player --project path/to/x.sgrproj\n"
        "                    [--scene scenes/main.sgrscene.json]\n"
        "                    [--frames N] [--duration SECONDS]\n"
        "                    [--net-host [addr:]port | --net-connect host[:port]]\n"
        "                    [--net-latency MS] [--net-loss PERCENT]\n"
        "                    [--log-level trace|debug|info|warn|error]\n"
        "                    [--warp] [--debug-layer] [--null-audio] [--portable]\n");
}

// 解析 "host:port" 或 "port"；无端口时默认 kDefaultPort。
bool ParseHostPort(std::string_view text, std::string& host, std::uint16_t& port) {
    const std::size_t separator = text.rfind(':');
    std::string_view portText = text;
    if (separator == std::string_view::npos) {
        host.clear();
    } else {
        host = std::string(text.substr(0, separator));
        portText = text.substr(separator + 1);
    }
    const int value = std::atoi(std::string(portText).c_str());
    if (value <= 0 || value > 65535) return false;
    port = static_cast<std::uint16_t>(value);
    return true;
}

// 场景路径解析：显式 --scene 优先，其次项目 defaultScene。
std::string ResolveScenePath(const stringra::editor::Project& project,
                             const PlayerOptions& options) {
    std::string relative = options.scenePath.empty() ? project.DefaultScene()
                                                     : options.scenePath;
    if (relative.empty()) return {};
    if (std::filesystem::path(relative).is_absolute()) return relative;
    if (auto resolved = project.Resolve(relative)) return resolved.value();
    return {};
}

// 从运行时世界第一个 Camera 实体推导渲染相机（TransformComponent + CameraComponent）。
bool BuildRuntimeCamera(stringra::scene::World& world, stringra::render::Camera& out) {
    const auto view = world.Registry().view<stringra::scene::CameraComponent,
                                            stringra::scene::TransformComponent>();
    for (auto handle : view) {
        const auto* cc = world.Registry().try_get<stringra::scene::CameraComponent>(handle);
        if (cc == nullptr) continue;

        stringra::scene::Entity entity;
        entity.handle = handle;
        entity.world  = &world;
        if (const auto* uuid = world.Registry().try_get<stringra::scene::UuidComponent>(handle)) {
            entity.uuid = uuid->uuid;
        }

        const glm::mat4 matrix = stringra::editor::ComputeEntityWorldMatrix(world, entity);
        out.position = glm::vec3(matrix[3]);

        // 去掉缩放后取前向，反推 pitch/yaw（与 Camera::Rotation 的 YXZ 约定一致）。
        glm::vec3 xAxis(matrix[0]);
        glm::vec3 yAxis(matrix[1]);
        glm::vec3 zAxis(matrix[2]);
        const float sx = glm::length(xAxis);
        const float sy = glm::length(yAxis);
        const float sz = glm::length(zAxis);
        if (sx > 1e-6f) xAxis /= sx;
        if (sy > 1e-6f) yAxis /= sy;
        if (sz > 1e-6f) zAxis /= sz;

        const glm::vec3 forward =
            glm::normalize(glm::mat3(xAxis, yAxis, zAxis) * glm::vec3(0.0f, 0.0f, -1.0f));
        out.pitchDeg = glm::degrees(std::asin(std::clamp(forward.y, -1.0f, 1.0f)));
        out.yawDeg   = glm::degrees(std::atan2(-forward.x, -forward.z));
        out.rollDeg  = 0.0f;

        out.orthographic = cc->orthographic;
        out.fovYDeg      = cc->fovYDeg;
        out.orthoSize    = cc->orthoSize;
        out.nearPlane    = cc->nearPlane;
        out.farPlane     = cc->farPlane;
        return true;
    }
    return false;
}

void WriteStats(float fps, float p95Ms, const stringra::render::SceneRenderer::Stats& stats,
                std::size_t entities, const stringra::editor::PieController& pie) {
    STRINGRA_LOG_INFO("stat",
                "fps={:.1f} p95={:.2f}ms drawCalls={} triangles={} entities={} "
                "physicsBodies={} audioVoices={} logicInstances={} play={}",
                fps, p95Ms, stats.drawCalls, stats.triangles, entities,
                pie.PhysicsBodyCount(), pie.AudioActiveVoiceCount(),
                pie.LogicInstanceCount(), pie.IsActive() ? 1 : 0);
}

} // namespace

static int RunPlayer(int argc, char** argv) {
    PlayerOptions options;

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
        } else if (arg == "--duration") {
            if (i + 1 >= argc) { PrintUsage(); return 2; }
            options.durationSeconds = std::atof(argv[++i]);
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
        } else if (arg == "--debug-layer") {
            options.enableDebugLayer = true;
        } else if (arg == "--null-audio") {
            options.nullAudio = true;
        } else if (arg == "--portable") {
            options.portable = true;
        } else if (arg == "--net-host") {
            if (i + 1 >= argc) { PrintUsage(); return 2; }
            options.netHost = argv[++i];
        } else if (arg == "--net-connect") {
            if (i + 1 >= argc) { PrintUsage(); return 2; }
            options.netConnect = argv[++i];
        } else if (arg == "--net-latency") {
            if (i + 1 >= argc) { PrintUsage(); return 2; }
            options.netLatencyMs = static_cast<unsigned>(std::atoi(argv[++i]));
        } else if (arg == "--net-loss") {
            if (i + 1 >= argc) { PrintUsage(); return 2; }
            options.netLossPercent = static_cast<float>(std::atof(argv[++i]));
        } else if (arg == "--help" || arg == "-h") {
            PrintUsage();
            return 0;
        } else {
            std::fprintf(stderr, "unknown argument: %s\n", argv[i]);
            PrintUsage();
            return 2;
        }
    }

    if (options.projectPath.empty()) {
        std::fprintf(stderr, "missing required --project\n");
        PrintUsage();
        return 2;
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
    logConfig.level    = options.logLevel;
    logConfig.directory = stringra::editor::paths::LogsDirectory();
    logConfig.baseName = "player";
    logConfig.toFile   = true;
    logConfig.toStdout = true;
    stringra::Log::Initialize(logConfig);

    STRINGRA_LOG_INFO("player", "Stringra player starting (M8)");

    // ---- 项目 / 场景 ----
    auto projectResult = stringra::editor::Project::Load(options.projectPath);
    if (!projectResult) {
        STRINGRA_LOG_CRITICAL("player", "open project failed: {}", projectResult.error().message);
        stringra::Log::Shutdown();
        return 1;
    }
    stringra::editor::Project project = std::move(projectResult.value());
    STRINGRA_LOG_INFO("player", "project: {} ({})", project.Name(), project.RootDirectory());

    const std::string scenePath = ResolveScenePath(project, options);
    if (scenePath.empty() || !std::filesystem::exists(scenePath)) {
        STRINGRA_LOG_CRITICAL("player", "scene not found: '{}'", scenePath);
        stringra::Log::Shutdown();
        return 1;
    }

    stringra::scene::World world;
    auto loadResult = stringra::scene::LoadScene(world, scenePath);
    if (!loadResult) {
        STRINGRA_LOG_CRITICAL("player", "scene load failed: {} ({})",
                        loadResult.error().message, scenePath);
        stringra::Log::Shutdown();
        return 1;
    }
    STRINGRA_LOG_INFO("player", "scene loaded: {} ({} entities)", scenePath, world.EntityCount());

    // ---- 资源索引 ----
    stringra::AssetDatabase assetDb(project.RootDirectory());
    (void)assetDb.Rescan();
    STRINGRA_LOG_INFO("asset", "indexed {} assets ({} errors)", assetDb.All().size(),
                assetDb.Errors().size());

    // ---- 平台 / 窗口 / 渲染设备 ----
    auto platformResult = stringra::CreatePlatform();
    if (!platformResult) {
        STRINGRA_LOG_CRITICAL("player", "platform init failed: {}", platformResult.error().message);
        stringra::Log::Shutdown();
        return 1;
    }
    std::unique_ptr<stringra::IPlatform> platform = std::move(platformResult.value());

    stringra::WindowDesc windowDesc;
    windowDesc.title  = fmt::format("Stringra Player | {}", project.Name());
    windowDesc.width  = 1280;   // AC-25 基线分辨率
    windowDesc.height = 720;
    auto windowResult = platform->CreateWindow(windowDesc);
    if (!windowResult) {
        STRINGRA_LOG_CRITICAL("player", "window creation failed: {}", windowResult.error().message);
        platform.reset();
        stringra::Log::Shutdown();
        return 1;
    }
    stringra::IWindow* window = windowResult.value();
    platform->SetTextInputEnabled(true);

    stringra::render::RenderDeviceDesc renderDesc;
    renderDesc.backbufferWidth  = window->GetPixelWidth();
    renderDesc.backbufferHeight = window->GetPixelHeight();
    renderDesc.enableDebugLayer = options.enableDebugLayer;
    renderDesc.preferWarp       = options.preferWarp;
    renderDesc.nativeWindow     = window->GetNativeHandle().hwnd;

    auto deviceResult = stringra::render_d3d11::CreateD3D11RenderDevice(renderDesc);
    if (!deviceResult) {
        STRINGRA_LOG_CRITICAL("player", "D3D11 device failed: {}", deviceResult.error().message);
        platform.reset();
        stringra::Log::Shutdown();
        return 1;
    }
    std::unique_ptr<stringra::render::IRenderDevice> device = std::move(deviceResult.value());
    STRINGRA_LOG_INFO("render", "backend={} warp={}", device->GetBackendName(), device->IsWarp());

    // ---- GPU 资源缓存（与编辑器共用实现）----
    stringra::editor::GpuResourceCache cache;
    cache.SetAssetDatabase(&assetDb);
    const stringra::editor::PipelineSources pipelineSources{
        {stringra::render_d3d11::shaders::BlinnPhongVSSource(), "VS_main",
         stringra::render_d3d11::shaders::BlinnPhongVS()},
        {stringra::render_d3d11::shaders::BlinnPhongPSSource(), "PS_main",
         stringra::render_d3d11::shaders::BlinnPhongPS()},
        {},   // Player 不需要选中描边管线
        {},
    };
    if (!cache.Initialize(*device, pipelineSources)) {
        STRINGRA_LOG_CRITICAL("player", "GPU resource cache init failed");
        device.reset();
        platform.reset();
        stringra::Log::Shutdown();
        return 1;
    }

    // ---- 运行时（PIE 世界：物理 / 音频 / 逻辑）----
    stringra::editor::PieController pie;
    stringra::editor::PieOptions pieOptions;
    pieOptions.nullAudio       = options.nullAudio;
    pieOptions.moduleDirectory = stringra::JoinPath(project.RootDirectory(), "Library/Modules");
    pieOptions.resolveClip = [&assetDb](stringra::AssetId id) -> std::string {
        const stringra::AssetMeta* meta = assetDb.Find(id);
        if (meta == nullptr || meta->missing) return {};
        auto absolute = assetDb.AbsolutePath(*meta);
        return absolute.ok() ? absolute.value() : std::string{};
    };

    // M9：可选网络角色（host 或 connect，二者互斥）。
#if defined(STRINGRA_NET_AVAILABLE)
    std::unique_ptr<stringra::net::NetworkRuntime> network;
    if (!options.netHost.empty() || !options.netConnect.empty()) {
        if (!options.netHost.empty() && !options.netConnect.empty()) {
            STRINGRA_LOG_CRITICAL("player", "--net-host and --net-connect are mutually exclusive");
            cache.Shutdown(*device);
            device.reset();
            platform.reset();
            stringra::Log::Shutdown();
            return 2;
        }
        network = std::make_unique<stringra::net::NetworkRuntime>();
        pieOptions.network = network.get();
    }
#endif

    std::string startError;
    if (!pie.Start(world, pieOptions, &startError)) {
        STRINGRA_LOG_CRITICAL("player", "cannot start runtime: {}", startError);
        cache.Shutdown(*device);
        device.reset();
        platform.reset();
        stringra::Log::Shutdown();
        return 1;
    }

#if defined(STRINGRA_NET_AVAILABLE)
    if (network != nullptr && pie.RuntimeWorld() != nullptr) {
        stringra::net::NetworkConfig config;
        config.simulation.latencyMs  = options.netLatencyMs;
        config.simulation.packetLoss = options.netLossPercent / 100.0f;
        if (!options.netHost.empty()) {
            std::string host;
            std::uint16_t port = static_cast<std::uint16_t>(stringra::net::kDefaultPort);
            if (!ParseHostPort(options.netHost, host, port)) {
                STRINGRA_LOG_CRITICAL("player", "invalid --net-host: {}", options.netHost);
            } else {
                config.address = host.empty() ? "0.0.0.0" : host;
                config.port = port;
                if (!network->StartServer(*pie.RuntimeWorld(), config)) {
                    STRINGRA_LOG_ERROR("player", "net host failed: {}", network->LastError());
                } else {
                    STRINGRA_LOG_INFO("player", "net server listening on port {}",
                                network->Status().port);
                }
            }
        } else {
            std::string host = "127.0.0.1";
            std::uint16_t port = static_cast<std::uint16_t>(stringra::net::kDefaultPort);
            if (!ParseHostPort(options.netConnect, host, port)) {
                STRINGRA_LOG_CRITICAL("player", "invalid --net-connect: {}", options.netConnect);
            } else {
                config.address = host.empty() ? "127.0.0.1" : host;
                config.port = port;
                if (!network->StartClient(*pie.RuntimeWorld(), config)) {
                    STRINGRA_LOG_ERROR("player", "net connect failed: {}", network->LastError());
                } else {
                    STRINGRA_LOG_INFO("player", "net client connecting to {}:{}",
                                config.address, config.port);
                }
            }
        }
    }
#endif

    // ---- 主循环 ----
    stringra::FrameClock clock;
    stringra::render::SceneRenderer renderer;
    stringra::render::SceneRenderer::Stats lastRenderStats{};
    std::size_t lastEntityCount = 0;

    double lastTitleUpdate = 0.0;
    double lastStatsLog = 0.0;

    while (true) {
        platform->PumpEvents();
        if (window->WantsClose() || platform->WantsQuit()) break;
        if (platform->Input().WasKeyPressed(stringra::Key::Escape)) {
            STRINGRA_LOG_INFO("player", "escape pressed, exiting");
            break;
        }

        clock.Tick();
        const stringra::FrameTimeStats& stats = clock.Stats();

        // 逻辑 → 物理 → 音频
#if defined(STRINGRA_NET_AVAILABLE)
        if (network != nullptr) network->Tick(stats.deltaSeconds);
#endif
        pie.Tick(stats.deltaSeconds);

        stringra::scene::World* runtimeWorld = pie.RuntimeWorld();
        if (runtimeWorld == nullptr) break;

        const float width  = static_cast<float>(window->GetPixelWidth());
        const float height = static_cast<float>(window->GetPixelHeight());
        const float aspect = width / std::max(1.0f, height);

        stringra::render::Camera camera;
        if (!BuildRuntimeCamera(*runtimeWorld, camera)) {
            // 理论上 Start 已校验相机存在；缺省视角避免黑屏硬崩。
            camera.position = glm::vec3(0.0f, 4.0f, 10.0f);
            camera.pitchDeg = -15.0f;
        }

        renderer.Clear();
        renderer.SetCamera(camera, aspect);
        renderer.SetSampler(cache.Sampler());
        stringra::editor::SubmitSceneDraws(*runtimeWorld, renderer, cache);

        device->BeginFrame();
        device->ClearBackbuffer(0.12f, 0.14f, 0.18f, 1.0f, 1.0f);
        device->SetViewport(0.0f, 0.0f, width, height);
        renderer.Render(*device, cache.pipeline);
        device->EndFrame();
        device->Present();

        lastRenderStats = renderer.GetStats();
        lastEntityCount = runtimeWorld->EntityCount();

        if (stats.totalSeconds - lastStatsLog >= 1.0) {
            lastStatsLog = stats.totalSeconds;
            WriteStats(stats.smoothedFps, stats.frameTimeP95Ms, lastRenderStats,
                       lastEntityCount, pie);
        }
        if (stats.totalSeconds - lastTitleUpdate >= 0.5) {
            lastTitleUpdate = stats.totalSeconds;
            window->SetTitle(fmt::format("Stringra Player | {} | {:.0f} FPS",
                                         project.Name(), stats.smoothedFps));
        }

        if (options.maxFrames > 0 &&
            stats.frameIndex >= static_cast<std::uint64_t>(options.maxFrames)) {
            STRINGRA_LOG_INFO("player", "--frames limit reached ({})", options.maxFrames);
            break;
        }
        if (options.durationSeconds > 0.0 && stats.totalSeconds >= options.durationSeconds) {
            STRINGRA_LOG_INFO("player", "--duration limit reached ({:.1f}s)", options.durationSeconds);
            break;
        }
    }

    const stringra::FrameTimeStats& finalStats = clock.Stats();
    STRINGRA_LOG_INFO("player", "player shutting down after {} frames", finalStats.frameIndex);
    WriteStats(finalStats.smoothedFps, finalStats.frameTimeP95Ms, lastRenderStats,
               lastEntityCount, pie);

#if defined(STRINGRA_NET_AVAILABLE)
    if (network != nullptr) network->Stop();
#endif
    pie.Stop();
    cache.Shutdown(*device);
    device.reset();

    window = nullptr;
    platform.reset();

    stringra::Log::Flush();
    stringra::Log::Shutdown();
    return 0;
}

int main(int argc, char** argv) {
    const int exitCode = RunPlayer(argc, argv);

    // 自动化运行（--frames/--duration）失败时不弹窗，避免阻塞 CI。
    bool automated = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--frames" || arg == "--duration" ||
            arg.rfind("--frames=", 0) == 0 || arg.rfind("--duration=", 0) == 0) {
            automated = true;
            break;
        }
    }

    if (exitCode != 0 && !automated) {
        stringra::ShowFatalError(
            "Stringra Player",
            "Player exited with code " + std::to_string(exitCode) +
                ".\nLogs: " + stringra::editor::paths::LogsDirectory());
    }
    stringra::Log::Flush();
    return exitCode;
}
