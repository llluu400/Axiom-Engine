#include "ax/core/Log.h"
#include "ax/core/Path.h"
#include "ax/core/Time.h"
#include "ax/platform/Input.h"
#include "ax/platform/Platform.h"
#include "ax/platform/Window.h"
#include "ax/render/Camera.h"
#include "ax/render/IRenderDevice.h"
#include "ax/render/Material.h"
#include "ax/render/Mesh.h"
#include "ax/render/RenderTypes.h"
#include "ax/render/SceneRenderer.h"
#include "ax/render_d3d11/D3D11Device.h"
#include "ax/render_d3d11/EmbeddedShaders.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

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
        "Axiom Sandbox (M2 render backend)\n"
        "Usage: sandbox [--log-level trace|debug|info|warn|error] [--frames N]\n"
        "  --frames N   自动运行 N 帧后退出（CI/冒烟测试用）\n");
}

// 上传 Mesh 到 GPU，填 mesh.vertexBuffer / mesh.indexBuffer
bool UploadMesh(ax::render::IRenderDevice& device, ax::render::Mesh& mesh,
                std::string_view debugName) {
    if (mesh.vertices.empty() || mesh.indices.empty()) return false;

    auto vbResult = device.CreateBuffer(
        ax::render::BufferDesc{
            mesh.vertices.size() * ax::render::StandardVertex::SizeBytes,
            ax::render::BufferUsage::Vertex,
            ax::render::MemoryUsage::Default,
            std::string(debugName) + "_VB"
        },
        mesh.vertices.data());
    if (!vbResult) return false;

    auto ibResult = device.CreateBuffer(
        ax::render::BufferDesc{
            mesh.indices.size() * sizeof(std::uint32_t),
            ax::render::BufferUsage::Index,
            ax::render::MemoryUsage::Default,
            std::string(debugName) + "_IB"
        },
        mesh.indices.data());
    if (!ibResult) return false;

    mesh.vertexBuffer = vbResult.value();
    mesh.indexBuffer  = ibResult.value();
    return true;
}

} // namespace

int main(int argc, char** argv) {
    ax::LogLevel logLevel = ax::LogLevel::Info;
    int maxFrames = 0;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--log-level") {
            if (i + 1 >= argc) { PrintUsage(); return 2; }
            bool ok = false;
            logLevel = ParseLogLevel(argv[++i], ok);
            if (!ok) { std::fprintf(stderr, "invalid log level: %s\n", argv[i]); return 2; }
        } else if (arg == "--frames") {
            if (i + 1 >= argc) { PrintUsage(); return 2; }
            maxFrames = std::atoi(argv[++i]);
        } else if (arg == "--help" || arg == "-h") {
            PrintUsage(); return 0;
        } else {
            std::fprintf(stderr, "unknown argument: %s\n", argv[i]);
            PrintUsage(); return 2;
        }
    }

    const std::string executableDirectory = ax::GetExecutableDirectory();
    const std::string logDirectory = ax::JoinPath(
        executableDirectory.empty() ? std::string(".") : executableDirectory, "Logs");

    ax::LogConfig logConfig;
    logConfig.level = logLevel;
    logConfig.directory = logDirectory;
    logConfig.baseName = "sandbox";
    logConfig.toFile = true;
    logConfig.toStdout = true;
    ax::Log::Initialize(logConfig);

    AX_LOG_INFO("core", "Axiom sandbox starting (M2 with D3D11 renderer)");

    // -----------------------------------------------------------
    // 平台层
    // -----------------------------------------------------------
    auto platformResult = ax::CreatePlatform();
    if (!platformResult) {
        AX_LOG_CRITICAL("platform", "failed to create platform: {}",
                        platformResult.error().message);
        ax::Log::Shutdown();
        return 1;
    }
    auto platform = std::move(platformResult.value());

    ax::WindowDesc windowDesc;
    windowDesc.title = "Axiom Sandbox | M2 Render";
    windowDesc.width = 1280;
    windowDesc.height = 720;
    auto windowResult = platform->CreateWindow(windowDesc);
    if (!windowResult) {
        AX_LOG_CRITICAL("platform", "failed to create window: {}",
                        windowResult.error().message);
        platform.reset();
        ax::Log::Shutdown();
        return 1;
    }
    ax::IWindow* window = windowResult.value();
    platform->SetTextInputEnabled(true);

    // -----------------------------------------------------------
    // D3D11 渲染设备
    // -----------------------------------------------------------
    ax::render::RenderDeviceDesc renderDesc;
    renderDesc.backbufferWidth  = window->GetPixelWidth();
    renderDesc.backbufferHeight = window->GetPixelHeight();
    renderDesc.enableDebugLayer = (logLevel <= ax::LogLevel::Debug);
    renderDesc.preferWarp       = false;

    // 从环境变量强制 WARP（CI 用）
    if (const char* warp = std::getenv("AX_D3D11_WARP");
        warp != nullptr && (*warp == '1' || *warp == 'true')) {
        renderDesc.preferWarp = true;
    }

    const ax::NativeWindowHandle native = window->GetNativeHandle();
    renderDesc.nativeWindow = native.hwnd;

    auto deviceResult = ax::render_d3d11::CreateD3D11RenderDevice(renderDesc);
    if (!deviceResult) {
        AX_LOG_CRITICAL("render", "failed to create D3D11 device: {}",
                        deviceResult.error().message);
        window = nullptr;
        platform.reset();
        ax::Log::Shutdown();
        return 1;
    }
    auto device = std::move(deviceResult.value());
    AX_LOG_INFO("render", "backend={} warp={}", device->GetBackendName(), device->IsWarp());

    // -----------------------------------------------------------
    // Blinn-Phong Pipeline
    // -----------------------------------------------------------
    ax::render::PipelineDesc pipelineDesc;
    pipelineDesc.debugName = "BlinnPhong";
    pipelineDesc.vertexShader.source       = ax::render_d3d11::shaders::BlinnPhongVSSource();
    pipelineDesc.vertexShader.entryPoint   = "VS_main";
    pipelineDesc.vertexShader.targetProfile = "vs_5_0";
    pipelineDesc.vertexShader.debugName    = "BlinnPhong_VS";
    pipelineDesc.vertexShader.bytecode     = ax::render_d3d11::shaders::BlinnPhongVS();
    pipelineDesc.pixelShader.source        = ax::render_d3d11::shaders::BlinnPhongPSSource();
    pipelineDesc.pixelShader.entryPoint    = "PS_main";
    pipelineDesc.pixelShader.targetProfile = "ps_5_0";
    pipelineDesc.pixelShader.debugName     = "BlinnPhong_PS";
    pipelineDesc.pixelShader.bytecode      = ax::render_d3d11::shaders::BlinnPhongPS();
    pipelineDesc.topology = ax::render::PrimitiveTopology::TriangleList;

    auto pipelineResult = device->CreatePipeline(pipelineDesc);
    if (!pipelineResult) {
        AX_LOG_CRITICAL("render", "failed to create pipeline: {}",
                        pipelineResult.error().message);
        device.reset(); window = nullptr; platform.reset(); ax::Log::Shutdown();
        return 1;
    }
    const auto pipeline = pipelineResult.value();

    // -----------------------------------------------------------
    // Mesh 原语 → GPU
    // -----------------------------------------------------------
    auto groundMesh = ax::render::primitives::MakePlane(20.0f, 1);
    groundMesh.debugName = "Ground";
    if (!UploadMesh(*device, groundMesh, "Ground")) {
        AX_LOG_ERROR("render", "failed to upload ground mesh");
    }

    auto cubeMesh = ax::render::primitives::MakeCube();
    cubeMesh.debugName = "Cube";
    if (!UploadMesh(*device, cubeMesh, "Cube")) {
        AX_LOG_ERROR("render", "failed to upload cube mesh");
    }

    auto sphereMesh = ax::render::primitives::MakeSphere(32, 16);
    sphereMesh.debugName = "Sphere";
    if (!UploadMesh(*device, sphereMesh, "Sphere")) {
        AX_LOG_ERROR("render", "failed to upload sphere mesh");
    }

    AX_LOG_INFO("render",
        "meshes uploaded: ground={}v/{}i cube={}v/{}i sphere={}v/{}i",
        groundMesh.vertices.size(), groundMesh.indices.size(),
        cubeMesh.vertices.size(), cubeMesh.indices.size(),
        sphereMesh.vertices.size(), sphereMesh.indices.size());

    // -----------------------------------------------------------
    // 场景：相机 + 灯光 + DrawCall
    // -----------------------------------------------------------
    ax::render::SceneRenderer scene;

    ax::render::Camera camera;
    camera.position  = glm::vec3(0.0f, 4.0f, 10.0f);
    camera.pitchDeg  = -15.0f;  // 俯视
    camera.yawDeg    = 0.0f;

    ax::render::DirectionalLight dirLight;
    dirLight.direction = glm::normalize(glm::vec3(-0.5f, -1.0f, 0.3f));
    dirLight.color     = glm::vec3(1.0f, 0.95f, 0.85f);
    dirLight.intensity = 1.2f;

    // 一个点光增加趣味
    std::vector<ax::render::PointLight> pointLights;
    ax::render::PointLight pl;
    pl.position  = glm::vec3(3.0f, 2.5f, 2.0f);
    pl.color     = glm::vec3(1.0f, 0.6f, 0.3f);
    pl.intensity = 8.0f;
    pl.range     = 15.0f;
    pointLights.push_back(pl);

    ax::FrameClock clock;
    double lastTitleUpdate = 0.0;
    double lastStatsLog = 0.0;

    // -----------------------------------------------------------
    // 主循环
    // -----------------------------------------------------------
    while (!window->WantsClose() && !platform->WantsQuit()) {
        platform->PumpEvents();

        ax::IInput& input = platform->Input();
        if (input.WasKeyPressed(ax::Key::Escape)) {
            AX_LOG_INFO("input", "escape pressed, exiting");
            break;
        }

        clock.Tick();
        const ax::FrameTimeStats& stats = clock.Stats();

        // 输入控制：左右 A/D 转相机 Yaw，W/S 俯仰
        float yawSpeed = 45.0f;   // deg/s
        float pitchSpeed = 30.0f; // deg/s
        if (input.IsKeyDown(ax::Key::A))   camera.yawDeg   -= yawSpeed   * stats.deltaSeconds;
        if (input.IsKeyDown(ax::Key::D))   camera.yawDeg   += yawSpeed   * stats.deltaSeconds;
        if (input.IsKeyDown(ax::Key::W))   camera.pitchDeg -= pitchSpeed * stats.deltaSeconds;
        if (input.IsKeyDown(ax::Key::S))   camera.pitchDeg += pitchSpeed * stats.deltaSeconds;

        // 强制上下限
        camera.pitchDeg = std::clamp(camera.pitchDeg, -89.0f, 89.0f);

        // 自动旋转时间
        const float t = static_cast<float>(stats.totalSeconds);

        // 根据窗口 resize 更新 device（简化：每帧都尝试 Resize —— 对大多数后端这是幂等的）
        const auto pixW = window->GetPixelWidth();
        const auto pixH = window->GetPixelHeight();
        // MVP 简化：不处理 resize（用户拉窗口会看到画面不刷新）

        // -------------------------------------------------------
        // 场景提交
        // -------------------------------------------------------
        scene.Clear();
        scene.SetCamera(camera,
            static_cast<float>(pixW) / std::max<decltype(pixH)>(1, pixH));
        scene.SetDirectionalLight(dirLight);
        scene.SetPointLights(pointLights);

        // 地面
        ax::render::Material groundMat;
        groundMat.albedo    = glm::vec3(0.45f, 0.45f, 0.50f);
        groundMat.debugName = "Ground";

        ax::render::Transform groundTransform;  // identity → 世界矩阵 = I
        groundTransform.position = glm::vec3(0.0f, -0.01f, 0.0f);  // 稍微压下去避免 z-fighting
        ax::render::DrawCall groundDC;
        groundDC.mesh        = &groundMesh;
        groundDC.material    = &groundMat;
        groundDC.worldMatrix = groundTransform.ToMatrix();
        groundDC.normalMatrix = groundTransform.NormalMatrix();
        scene.Submit(groundDC);

        // 旋转立方体
        ax::render::Material cubeMat;
        cubeMat.albedo    = glm::vec3(1.0f, 0.55f, 0.25f);
        cubeMat.debugName = "Cube";

        ax::render::Transform cubeTransform;
        cubeTransform.position = glm::vec3(-2.0f, 1.0f, 0.0f);
        cubeTransform.rotation = glm::angleAxis(t * 1.5f, glm::vec3(0.0f, 1.0f, 0.0f)) *
                                 glm::angleAxis(t * 0.7f, glm::vec3(0.7f, 0.0f, 0.7f));
        cubeTransform.scale = glm::vec3(1.0f);

        ax::render::DrawCall cubeDC;
        cubeDC.mesh        = &cubeMesh;
        cubeDC.material    = &cubeMat;
        cubeDC.worldMatrix = cubeTransform.ToMatrix();
        cubeDC.normalMatrix = cubeTransform.NormalMatrix();
        scene.Submit(cubeDC);

        // 弹跳球
        ax::render::Material sphereMat;
        sphereMat.albedo    = glm::vec3(0.3f, 0.7f, 1.0f);
        sphereMat.debugName = "Sphere";

        ax::render::Transform sphereTransform;
        sphereTransform.position = glm::vec3(2.0f, 0.6f + 0.3f * std::sin(t * 2.0f), 1.0f);

        ax::render::DrawCall sphereDC;
        sphereDC.mesh        = &sphereMesh;
        sphereDC.material    = &sphereMat;
        sphereDC.worldMatrix = sphereTransform.ToMatrix();
        sphereDC.normalMatrix = sphereTransform.NormalMatrix();
        scene.Submit(sphereDC);

        // 旋转点光
        pointLights[0].position.x = 3.0f * std::cos(t * 0.8f);
        pointLights[0].position.z = 3.0f * std::sin(t * 0.8f);

        // -------------------------------------------------------
        // 提交给 GPU
        // -------------------------------------------------------
        device->ClearBackbuffer(0.12f, 0.14f, 0.18f, 1.0f, 1.0f);
        device->BeginFrame();

        // 视口
        device->SetViewport(0.0f, 0.0f,
            static_cast<float>(pixW), static_cast<float>(pixH));

        scene.Render(*device, pipeline);

        device->EndFrame();
        device->Present();

        // -------------------------------------------------------
        // FPS 标题 & 统计
        // -------------------------------------------------------
        if (stats.totalSeconds - lastTitleUpdate >= 0.25) {
            lastTitleUpdate = stats.totalSeconds;
            window->SetTitle(fmt::format(
                "Axiom Sandbox | {}x{} | FPS {:.1f} | frame {} | A/D yaw W/S pitch",
                window->GetWidth(), window->GetHeight(),
                stats.smoothedFps, stats.frameIndex));
        }

        if (stats.totalSeconds - lastStatsLog >= 1.0) {
            lastStatsLog = stats.totalSeconds;
            AX_LOG_INFO("render",
                "frame={} fps={:.1f} p95={:.2f}ms backend={}",
                stats.frameIndex, stats.smoothedFps,
                stats.frameTimeP95Ms, device->GetBackendName());
        }

        if (maxFrames > 0 && stats.frameIndex >= static_cast<std::uint64_t>(maxFrames)) {
            AX_LOG_INFO("core", "--frames limit reached ({})", maxFrames);
            break;
        }
    }

    AX_LOG_INFO("core", "sandbox shutting down after {} frames",
                clock.Stats().frameIndex);

    // 清理 GPU 资源
    device->DestroyPipeline(pipeline);
    device->DestroyBuffer(groundMesh.vertexBuffer);
    device->DestroyBuffer(groundMesh.indexBuffer);
    device->DestroyBuffer(cubeMesh.vertexBuffer);
    device->DestroyBuffer(cubeMesh.indexBuffer);
    device->DestroyBuffer(sphereMesh.vertexBuffer);
    device->DestroyBuffer(sphereMesh.indexBuffer);
    device.reset();

    ax::Log::Flush();
    window = nullptr;
    platform.reset();
    ax::Log::Shutdown();
    return 0;
}
