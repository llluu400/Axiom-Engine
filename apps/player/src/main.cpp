#include "ax/assets/AssetDatabase.h"
#include "ax/core/Log.h"
#include "ax/core/Path.h"
#include "ax/core/Time.h"
#include "ax/editor_core/GpuResourceCache.h"
#include "ax/editor_core/Picking.h"
#include "ax/editor_core/PieController.h"
#include "ax/editor_core/Project.h"
#include "ax/editor_core/SceneDraw.h"
#include "ax/platform/FatalError.h"
#include "ax/platform/Input.h"
#include "ax/platform/Platform.h"
#include "ax/platform/Window.h"
#include "ax/render/Camera.h"
#include "ax/render/SceneRenderer.h"
#include "ax/render_d3d11/D3D11Device.h"
#include "ax/render_d3d11/EmbeddedShaders.h"
#include "ax/scene/Serialization.h"
#include "ax/scene/World.h"
#include "ax/scene/components/CameraComponent.h"
#include "ax/scene/components/TransformComponent.h"

#if defined(AX_NET_AVAILABLE)
#include "ax/net/NetworkRuntime.h"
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
    std::string projectPath;          // .axproj / .axproject.json（必填）
    std::string scenePath;            // 可选覆盖（相对项目根或绝对）
    int         maxFrames = 0;        // >0 时按帧退出（CI 冒烟）
    double      durationSeconds = 0.0; // >0 时按秒退出（AC-25 的 5 秒基线）
    ax::LogLevel logLevel = ax::LogLevel::Info;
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
        "Axiom Player (M8)\n"
        "Usage: axiom_player --project path/to/x.axproj\n"
        "                    [--scene scenes/main.axscene.json]\n"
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
std::string ResolveScenePath(const ax::editor::Project& project,
                             const PlayerOptions& options) {
    std::string relative = options.scenePath.empty() ? project.DefaultScene()
                                                     : options.scenePath;
    if (relative.empty()) return {};
    if (std::filesystem::path(relative).is_absolute()) return relative;
    if (auto resolved = project.Resolve(relative)) return resolved.value();
    return {};
}

// 从运行时世界第一个 Camera 实体推导渲染相机（TransformComponent + CameraComponent）。
bool BuildRuntimeCamera(ax::scene::World& world, ax::render::Camera& out) {
    const auto view = world.Registry().view<ax::scene::CameraComponent,
                                            ax::scene::TransformComponent>();
    for (auto handle : view) {
        const auto* cc = world.Registry().try_get<ax::scene::CameraComponent>(handle);
        if (cc == nullptr) continue;

        ax::scene::Entity entity;
        entity.handle = handle;
        entity.world  = &world;
        if (const auto* uuid = world.Registry().try_get<ax::scene::UuidComponent>(handle)) {
            entity.uuid = uuid->uuid;
        }

        const glm::mat4 matrix = ax::editor::ComputeEntityWorldMatrix(world, entity);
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

void WriteStats(float fps, float p95Ms, const ax::render::SceneRenderer::Stats& stats,
                std::size_t entities, const ax::editor::PieController& pie) {
    AX_LOG_INFO("stat",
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
    logConfig.level    = options.logLevel;
    logConfig.directory = ax::editor::paths::LogsDirectory();
    logConfig.baseName = "player";
    logConfig.toFile   = true;
    logConfig.toStdout = true;
    ax::Log::Initialize(logConfig);

    AX_LOG_INFO("player", "Axiom player starting (M8)");

    // ---- 项目 / 场景 ----
    auto projectResult = ax::editor::Project::Load(options.projectPath);
    if (!projectResult) {
        AX_LOG_CRITICAL("player", "open project failed: {}", projectResult.error().message);
        ax::Log::Shutdown();
        return 1;
    }
    ax::editor::Project project = std::move(projectResult.value());
    AX_LOG_INFO("player", "project: {} ({})", project.Name(), project.RootDirectory());

    const std::string scenePath = ResolveScenePath(project, options);
    if (scenePath.empty() || !std::filesystem::exists(scenePath)) {
        AX_LOG_CRITICAL("player", "scene not found: '{}'", scenePath);
        ax::Log::Shutdown();
        return 1;
    }

    ax::scene::World world;
    auto loadResult = ax::scene::LoadScene(world, scenePath);
    if (!loadResult) {
        AX_LOG_CRITICAL("player", "scene load failed: {} ({})",
                        loadResult.error().message, scenePath);
        ax::Log::Shutdown();
        return 1;
    }
    AX_LOG_INFO("player", "scene loaded: {} ({} entities)", scenePath, world.EntityCount());

    // ---- 资源索引 ----
    ax::AssetDatabase assetDb(project.RootDirectory());
    (void)assetDb.Rescan();
    AX_LOG_INFO("asset", "indexed {} assets ({} errors)", assetDb.All().size(),
                assetDb.Errors().size());

    // ---- 平台 / 窗口 / 渲染设备 ----
    auto platformResult = ax::CreatePlatform();
    if (!platformResult) {
        AX_LOG_CRITICAL("player", "platform init failed: {}", platformResult.error().message);
        ax::Log::Shutdown();
        return 1;
    }
    std::unique_ptr<ax::IPlatform> platform = std::move(platformResult.value());

    ax::WindowDesc windowDesc;
    windowDesc.title  = fmt::format("Axiom Player | {}", project.Name());
    windowDesc.width  = 1280;   // AC-25 基线分辨率
    windowDesc.height = 720;
    auto windowResult = platform->CreateWindow(windowDesc);
    if (!windowResult) {
        AX_LOG_CRITICAL("player", "window creation failed: {}", windowResult.error().message);
        platform.reset();
        ax::Log::Shutdown();
        return 1;
    }
    ax::IWindow* window = windowResult.value();
    platform->SetTextInputEnabled(true);

    ax::render::RenderDeviceDesc renderDesc;
    renderDesc.backbufferWidth  = window->GetPixelWidth();
    renderDesc.backbufferHeight = window->GetPixelHeight();
    renderDesc.enableDebugLayer = options.enableDebugLayer;
    renderDesc.preferWarp       = options.preferWarp;
    renderDesc.nativeWindow     = window->GetNativeHandle().hwnd;

    auto deviceResult = ax::render_d3d11::CreateD3D11RenderDevice(renderDesc);
    if (!deviceResult) {
        AX_LOG_CRITICAL("player", "D3D11 device failed: {}", deviceResult.error().message);
        platform.reset();
        ax::Log::Shutdown();
        return 1;
    }
    std::unique_ptr<ax::render::IRenderDevice> device = std::move(deviceResult.value());
    AX_LOG_INFO("render", "backend={} warp={}", device->GetBackendName(), device->IsWarp());

    // ---- GPU 资源缓存（与编辑器共用实现）----
    ax::editor::GpuResourceCache cache;
    cache.SetAssetDatabase(&assetDb);
    const ax::editor::PipelineSources pipelineSources{
        {ax::render_d3d11::shaders::BlinnPhongVSSource(), "VS_main",
         ax::render_d3d11::shaders::BlinnPhongVS()},
        {ax::render_d3d11::shaders::BlinnPhongPSSource(), "PS_main",
         ax::render_d3d11::shaders::BlinnPhongPS()},
        {},   // Player 不需要选中描边管线
        {},
    };
    if (!cache.Initialize(*device, pipelineSources)) {
        AX_LOG_CRITICAL("player", "GPU resource cache init failed");
        device.reset();
        platform.reset();
        ax::Log::Shutdown();
        return 1;
    }

    // ---- 运行时（PIE 世界：物理 / 音频 / 逻辑）----
    ax::editor::PieController pie;
    ax::editor::PieOptions pieOptions;
    pieOptions.nullAudio       = options.nullAudio;
    pieOptions.moduleDirectory = ax::JoinPath(project.RootDirectory(), "Library/Modules");
    pieOptions.resolveClip = [&assetDb](ax::AssetId id) -> std::string {
        const ax::AssetMeta* meta = assetDb.Find(id);
        if (meta == nullptr || meta->missing) return {};
        auto absolute = assetDb.AbsolutePath(*meta);
        return absolute.ok() ? absolute.value() : std::string{};
    };

    // M9：可选网络角色（host 或 connect，二者互斥）。
#if defined(AX_NET_AVAILABLE)
    std::unique_ptr<ax::net::NetworkRuntime> network;
    if (!options.netHost.empty() || !options.netConnect.empty()) {
        if (!options.netHost.empty() && !options.netConnect.empty()) {
            AX_LOG_CRITICAL("player", "--net-host and --net-connect are mutually exclusive");
            cache.Shutdown(*device);
            device.reset();
            platform.reset();
            ax::Log::Shutdown();
            return 2;
        }
        network = std::make_unique<ax::net::NetworkRuntime>();
        pieOptions.network = network.get();
    }
#endif

    std::string startError;
    if (!pie.Start(world, pieOptions, &startError)) {
        AX_LOG_CRITICAL("player", "cannot start runtime: {}", startError);
        cache.Shutdown(*device);
        device.reset();
        platform.reset();
        ax::Log::Shutdown();
        return 1;
    }

#if defined(AX_NET_AVAILABLE)
    if (network != nullptr && pie.RuntimeWorld() != nullptr) {
        ax::net::NetworkConfig config;
        config.simulation.latencyMs  = options.netLatencyMs;
        config.simulation.packetLoss = options.netLossPercent / 100.0f;
        if (!options.netHost.empty()) {
            std::string host;
            std::uint16_t port = static_cast<std::uint16_t>(ax::net::kDefaultPort);
            if (!ParseHostPort(options.netHost, host, port)) {
                AX_LOG_CRITICAL("player", "invalid --net-host: {}", options.netHost);
            } else {
                config.address = host.empty() ? "0.0.0.0" : host;
                config.port = port;
                if (!network->StartServer(*pie.RuntimeWorld(), config)) {
                    AX_LOG_ERROR("player", "net host failed: {}", network->LastError());
                } else {
                    AX_LOG_INFO("player", "net server listening on port {}",
                                network->Status().port);
                }
            }
        } else {
            std::string host = "127.0.0.1";
            std::uint16_t port = static_cast<std::uint16_t>(ax::net::kDefaultPort);
            if (!ParseHostPort(options.netConnect, host, port)) {
                AX_LOG_CRITICAL("player", "invalid --net-connect: {}", options.netConnect);
            } else {
                config.address = host.empty() ? "127.0.0.1" : host;
                config.port = port;
                if (!network->StartClient(*pie.RuntimeWorld(), config)) {
                    AX_LOG_ERROR("player", "net connect failed: {}", network->LastError());
                } else {
                    AX_LOG_INFO("player", "net client connecting to {}:{}",
                                config.address, config.port);
                }
            }
        }
    }
#endif

    // ---- 主循环 ----
    ax::FrameClock clock;
    ax::render::SceneRenderer renderer;
    ax::render::SceneRenderer::Stats lastRenderStats{};
    std::size_t lastEntityCount = 0;

    double lastTitleUpdate = 0.0;
    double lastStatsLog = 0.0;

    while (true) {
        platform->PumpEvents();
        if (window->WantsClose() || platform->WantsQuit()) break;
        if (platform->Input().WasKeyPressed(ax::Key::Escape)) {
            AX_LOG_INFO("player", "escape pressed, exiting");
            break;
        }

        clock.Tick();
        const ax::FrameTimeStats& stats = clock.Stats();

        // 逻辑 → 物理 → 音频
#if defined(AX_NET_AVAILABLE)
        if (network != nullptr) network->Tick(stats.deltaSeconds);
#endif
        pie.Tick(stats.deltaSeconds);

        ax::scene::World* runtimeWorld = pie.RuntimeWorld();
        if (runtimeWorld == nullptr) break;

        const float width  = static_cast<float>(window->GetPixelWidth());
        const float height = static_cast<float>(window->GetPixelHeight());
        const float aspect = width / std::max(1.0f, height);

        ax::render::Camera camera;
        if (!BuildRuntimeCamera(*runtimeWorld, camera)) {
            // 理论上 Start 已校验相机存在；缺省视角避免黑屏硬崩。
            camera.position = glm::vec3(0.0f, 4.0f, 10.0f);
            camera.pitchDeg = -15.0f;
        }

        renderer.Clear();
        renderer.SetCamera(camera, aspect);
        renderer.SetSampler(cache.Sampler());
        ax::editor::SubmitSceneDraws(*runtimeWorld, renderer, cache);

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
            window->SetTitle(fmt::format("Axiom Player | {} | {:.0f} FPS",
                                         project.Name(), stats.smoothedFps));
        }

        if (options.maxFrames > 0 &&
            stats.frameIndex >= static_cast<std::uint64_t>(options.maxFrames)) {
            AX_LOG_INFO("player", "--frames limit reached ({})", options.maxFrames);
            break;
        }
        if (options.durationSeconds > 0.0 && stats.totalSeconds >= options.durationSeconds) {
            AX_LOG_INFO("player", "--duration limit reached ({:.1f}s)", options.durationSeconds);
            break;
        }
    }

    const ax::FrameTimeStats& finalStats = clock.Stats();
    AX_LOG_INFO("player", "player shutting down after {} frames", finalStats.frameIndex);
    WriteStats(finalStats.smoothedFps, finalStats.frameTimeP95Ms, lastRenderStats,
               lastEntityCount, pie);

#if defined(AX_NET_AVAILABLE)
    if (network != nullptr) network->Stop();
#endif
    pie.Stop();
    cache.Shutdown(*device);
    device.reset();

    window = nullptr;
    platform.reset();

    ax::Log::Flush();
    ax::Log::Shutdown();
    return 0;
}

// A4：启动失败时给出可读提示（自动化 --frames/--duration 跳过，避免阻塞 CI）。
int main(int argc, char** argv) {
    bool automated = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--frames" || arg == "--duration") { automated = true; break; }
    }

    const int exitCode = RunPlayer(argc, argv);
    if (exitCode != 0 && !automated) {
        std::string message = "Axiom Player 启动失败（退出码 " + std::to_string(exitCode) +
                              "）。\n\n日志目录:\n" + ax::editor::paths::LogsDirectory() +
                              "\n\n请查看日志或将日志目录一并反馈。";
        ax::ShowFatalError("Axiom Player", message);
    }
    return exitCode;
}
