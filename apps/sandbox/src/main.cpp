#include "stringra/core/Log.h"
#include "stringra/core/Path.h"
#include "stringra/core/Time.h"
#include "stringra/platform/Input.h"
#include "stringra/platform/Platform.h"
#include "stringra/platform/Window.h"
#include "stringra/render/Camera.h"
#include "stringra/render/IRenderDevice.h"
#include "stringra/render/Material.h"
#include "stringra/render/Mesh.h"
#include "stringra/render/RenderTypes.h"
#include "stringra/render/SceneRenderer.h"
#include "stringra/render_d3d11/D3D11Device.h"
#include "stringra/render_d3d11/EmbeddedShaders.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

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
        "Stringra Sandbox (M2 render backend)\n"
        "Usage: sandbox [--log-level trace|debug|info|warn|error] [--frames N]\n"
        "  --frames N   自动运行 N 帧后退出（CI/冒烟测试用）\n");
}

// 上传 Mesh 到 GPU，填 mesh.vertexBuffer / mesh.indexBuffer
bool UploadMesh(stringra::render::IRenderDevice& device, stringra::render::Mesh& mesh,
                std::string_view debugName) {
    if (mesh.vertices.empty() || mesh.indices.empty()) return false;

    auto vbResult = device.CreateBuffer(
        stringra::render::BufferDesc{
            mesh.vertices.size() * stringra::render::StandardVertex::SizeBytes,
            stringra::render::BufferUsage::Vertex,
            stringra::render::MemoryUsage::Default,
            std::string(debugName) + "_VB"
        },
        mesh.vertices.data());
    if (!vbResult) return false;

    auto ibResult = device.CreateBuffer(
        stringra::render::BufferDesc{
            mesh.indices.size() * sizeof(std::uint32_t),
            stringra::render::BufferUsage::Index,
            stringra::render::MemoryUsage::Default,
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
    stringra::LogLevel logLevel = stringra::LogLevel::Info;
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

    const std::string executableDirectory = stringra::GetExecutableDirectory();
    const std::string logDirectory = stringra::JoinPath(
        executableDirectory.empty() ? std::string(".") : executableDirectory, "Logs");

    stringra::LogConfig logConfig;
    logConfig.level = logLevel;
    logConfig.directory = logDirectory;
    logConfig.baseName = "sandbox";
    logConfig.toFile = true;
    logConfig.toStdout = true;
    stringra::Log::Initialize(logConfig);

    STRINGRA_LOG_INFO("core", "Stringra sandbox starting (M2 with D3D11 renderer)");

    // -----------------------------------------------------------
    // 平台层
    // -----------------------------------------------------------
    auto platformResult = stringra::CreatePlatform();
    if (!platformResult) {
        STRINGRA_LOG_CRITICAL("platform", "failed to create platform: {}",
                        platformResult.error().message);
        stringra::Log::Shutdown();
        return 1;
    }
    auto platform = std::move(platformResult.value());

    stringra::WindowDesc windowDesc;
    windowDesc.title = "Stringra Sandbox | M2 Render";
    windowDesc.width = 1280;
    windowDesc.height = 720;
    auto windowResult = platform->CreateWindow(windowDesc);
    if (!windowResult) {
        STRINGRA_LOG_CRITICAL("platform", "failed to create window: {}",
                        windowResult.error().message);
        platform.reset();
        stringra::Log::Shutdown();
        return 1;
    }
    stringra::IWindow* window = windowResult.value();
    platform->SetTextInputEnabled(true);

    // -----------------------------------------------------------
    // D3D11 渲染设备
    // -----------------------------------------------------------
    stringra::render::RenderDeviceDesc renderDesc;
    renderDesc.backbufferWidth  = window->GetPixelWidth();
    renderDesc.backbufferHeight = window->GetPixelHeight();
    renderDesc.enableDebugLayer = (logLevel <= stringra::LogLevel::Debug);
    renderDesc.preferWarp       = false;

    // 从环境变量强制 WARP（CI 用）
    if (const char* warp = std::getenv("STRINGRA_D3D11_WARP");
        warp != nullptr && (*warp == '1' || *warp == 'true')) {
        renderDesc.preferWarp = true;
    }

    const stringra::NativeWindowHandle native = window->GetNativeHandle();
    renderDesc.nativeWindow = native.hwnd;

    auto deviceResult = stringra::render_d3d11::CreateD3D11RenderDevice(renderDesc);
    if (!deviceResult) {
        STRINGRA_LOG_CRITICAL("render", "failed to create D3D11 device: {}",
                        deviceResult.error().message);
        window = nullptr;
        platform.reset();
        stringra::Log::Shutdown();
        return 1;
    }
    auto device = std::move(deviceResult.value());
    STRINGRA_LOG_INFO("render", "backend={} warp={}", device->GetBackendName(), device->IsWarp());

    // -----------------------------------------------------------
    // Blinn-Phong Pipeline
    // -----------------------------------------------------------
    stringra::render::PipelineDesc pipelineDesc;
    pipelineDesc.debugName = "BlinnPhong";
    pipelineDesc.vertexShader.source        = stringra::render_d3d11::shaders::BlinnPhongVSSource();
    pipelineDesc.vertexShader.entryPoint    = "VS_main";
    pipelineDesc.vertexShader.targetProfile = "vs_5_0";
    pipelineDesc.vertexShader.bytecode      = stringra::render_d3d11::shaders::BlinnPhongVS();
    pipelineDesc.vertexShader.debugName     = "BlinnPhong_VS";
    pipelineDesc.pixelShader.source         = stringra::render_d3d11::shaders::BlinnPhongPSSource();
    pipelineDesc.pixelShader.entryPoint     = "PS_main";
    pipelineDesc.pixelShader.targetProfile  = "ps_5_0";
    pipelineDesc.pixelShader.bytecode       = stringra::render_d3d11::shaders::BlinnPhongPS();
    pipelineDesc.pixelShader.debugName      = "BlinnPhong_PS";
    pipelineDesc.topology = stringra::render::PrimitiveTopology::TriangleList;

    auto pipelineResult = device->CreatePipeline(pipelineDesc);
    if (!pipelineResult) {
        STRINGRA_LOG_CRITICAL("render", "failed to create pipeline: {}",
                        pipelineResult.error().message);
        device.reset(); window = nullptr; platform.reset(); stringra::Log::Shutdown();
        return 1;
    }
    const auto pipeline = pipelineResult.value();

    // -----------------------------------------------------------
    // Mesh 原语 → GPU
    // -----------------------------------------------------------
    auto groundMesh = stringra::render::primitives::MakePlane(20.0f, 1);
    groundMesh.debugName = "Ground";
    if (!UploadMesh(*device, groundMesh, "Ground")) {
        STRINGRA_LOG_ERROR("render", "failed to upload ground mesh");
    }

    auto cubeMesh = stringra::render::primitives::MakeCube();
    cubeMesh.debugName = "Cube";
    if (!UploadMesh(*device, cubeMesh, "Cube")) {
        STRINGRA_LOG_ERROR("render", "failed to upload cube mesh");
    }

    auto sphereMesh = stringra::render::primitives::MakeSphere(32, 16);
    sphereMesh.debugName = "Sphere";
    if (!UploadMesh(*device, sphereMesh, "Sphere")) {
        STRINGRA_LOG_ERROR("render", "failed to upload sphere mesh");
    }

    STRINGRA_LOG_INFO("render",
        "meshes uploaded: ground={}v/{}i cube={}v/{}i sphere={}v/{}i",
        groundMesh.vertices.size(), groundMesh.indices.size(),
        cubeMesh.vertices.size(), cubeMesh.indices.size(),
        sphereMesh.vertices.size(), sphereMesh.indices.size());

    // -----------------------------------------------------------
    // 场景：相机 + 灯光 + DrawCall
    // -----------------------------------------------------------
    stringra::render::SceneRenderer scene;

    stringra::render::Camera camera;
    camera.position  = glm::vec3(0.0f, 4.0f, 10.0f);
    camera.pitchDeg  = -15.0f;  // 俯视
    camera.yawDeg    = 0.0f;

    stringra::render::DirectionalLight dirLight;
    dirLight.direction = glm::normalize(glm::vec3(-0.5f, -1.0f, 0.3f));
    dirLight.color     = glm::vec3(1.0f, 0.95f, 0.85f);
    dirLight.intensity = 1.2f;

    // 一个点光增加趣味
    std::vector<stringra::render::PointLight> pointLights;
    stringra::render::PointLight pl;
    pl.position  = glm::vec3(3.0f, 2.5f, 2.0f);
    pl.color     = glm::vec3(1.0f, 0.6f, 0.3f);
    pl.intensity = 8.0f;
    pl.range     = 15.0f;
    pointLights.push_back(pl);

    stringra::FrameClock clock;
    double lastTitleUpdate = 0.0;
    double lastStatsLog = 0.0;

    // -----------------------------------------------------------
    // 主循环
    // -----------------------------------------------------------
    while (!window->WantsClose() && !platform->WantsQuit()) {
        platform->PumpEvents();

        stringra::IInput& input = platform->Input();
        if (input.WasKeyPressed(stringra::Key::Escape)) {
            STRINGRA_LOG_INFO("input", "escape pressed, exiting");
            break;
        }

        clock.Tick();
        const stringra::FrameTimeStats& stats = clock.Stats();

        // 输入控制：左右 A/D 转相机 Yaw，W/S 俯仰
        float yawSpeed = 45.0f;   // deg/s
        float pitchSpeed = 30.0f; // deg/s
        if (input.IsKeyDown(stringra::Key::A))   camera.yawDeg   -= yawSpeed   * stats.deltaSeconds;
        if (input.IsKeyDown(stringra::Key::D))   camera.yawDeg   += yawSpeed   * stats.deltaSeconds;
        if (input.IsKeyDown(stringra::Key::W))   camera.pitchDeg -= pitchSpeed * stats.deltaSeconds;
        if (input.IsKeyDown(stringra::Key::S))   camera.pitchDeg += pitchSpeed * stats.deltaSeconds;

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
        stringra::render::Material groundMat;
        groundMat.albedo    = glm::vec3(0.45f, 0.45f, 0.50f);
        groundMat.debugName = "Ground";

        stringra::render::Transform groundTransform;  // identity → 世界矩阵 = I
        groundTransform.position = glm::vec3(0.0f, -0.01f, 0.0f);  // 稍微压下去避免 z-fighting
        stringra::render::DrawCall groundDC;
        groundDC.mesh        = &groundMesh;
        groundDC.material    = &groundMat;
        groundDC.worldMatrix = groundTransform.ToMatrix();
        groundDC.normalMatrix = groundTransform.NormalMatrix();
        scene.Submit(groundDC);

        // 旋转立方体
        stringra::render::Material cubeMat;
        cubeMat.albedo    = glm::vec3(1.0f, 0.55f, 0.25f);
        cubeMat.debugName = "Cube";

        stringra::render::Transform cubeTransform;
        cubeTransform.position = glm::vec3(-2.0f, 1.0f, 0.0f);
        cubeTransform.rotation = glm::angleAxis(t * 1.5f, glm::vec3(0.0f, 1.0f, 0.0f)) *
                                 glm::angleAxis(t * 0.7f, glm::vec3(0.7f, 0.0f, 0.7f));
        cubeTransform.scale = glm::vec3(1.0f);

        stringra::render::DrawCall cubeDC;
        cubeDC.mesh        = &cubeMesh;
        cubeDC.material    = &cubeMat;
        cubeDC.worldMatrix = cubeTransform.ToMatrix();
        cubeDC.normalMatrix = cubeTransform.NormalMatrix();
        scene.Submit(cubeDC);

        // 弹跳球
        stringra::render::Material sphereMat;
        sphereMat.albedo    = glm::vec3(0.3f, 0.7f, 1.0f);
        sphereMat.debugName = "Sphere";

        stringra::render::Transform sphereTransform;
        sphereTransform.position = glm::vec3(2.0f, 0.6f + 0.3f * std::sin(t * 2.0f), 1.0f);

        stringra::render::DrawCall sphereDC;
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
                "Stringra Sandbox | {}x{} | FPS {:.1f} | frame {} | A/D yaw W/S pitch",
                window->GetWidth(), window->GetHeight(),
                stats.smoothedFps, stats.frameIndex));
        }

        if (stats.totalSeconds - lastStatsLog >= 1.0) {
            lastStatsLog = stats.totalSeconds;
            STRINGRA_LOG_INFO("render",
                "frame={} fps={:.1f} p95={:.2f}ms backend={}",
                stats.frameIndex, stats.smoothedFps,
                stats.frameTimeP95Ms, device->GetBackendName());
        }

        if (maxFrames > 0 && stats.frameIndex >= static_cast<std::uint64_t>(maxFrames)) {
            STRINGRA_LOG_INFO("core", "--frames limit reached ({})", maxFrames);
            break;
        }
    }

    STRINGRA_LOG_INFO("core", "sandbox shutting down after {} frames",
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

    stringra::Log::Flush();
    window = nullptr;
    platform.reset();
    stringra::Log::Shutdown();
    return 0;
}
