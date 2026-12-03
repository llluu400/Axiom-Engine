#include "EditorApp.h"

#include "panels/Panels.h"

#include "stringra/assets/AssetDatabase.h"
#include "stringra/assets/AssetTypes.h"
#include "stringra/assets/Importer.h"
#include "stringra/core/Path.h"
#include "stringra/core/Time.h"
#include "stringra/core/Uuid.h"
#include "stringra/editor_core/EditorCommands.h"
#include "stringra/editor_core/Picking.h"
#include "stringra/editor_core/SceneDraw.h"
#include "stringra/platform/Input.h"
#include "stringra/platform/Process.h"
#include "stringra/platform/Window.h"
#include "stringra/render/Camera.h"
#include "stringra/render/SceneRenderer.h"
#include "stringra/render_d3d11/D3D11Device.h"
#include "stringra/render_d3d11/EmbeddedShaders.h"
#include "stringra/scene/Serialization.h"
#include "stringra/scene/components/AudioSourceComponent.h"
#include "stringra/scene/components/CameraComponent.h"
#include "stringra/scene/components/Hierarchy.h"
#include "stringra/scene/components/LightComponents.h"
#include "stringra/scene/components/MeshRendererComponent.h"
#include "stringra/scene/components/TransformComponent.h"

#if defined(STRINGRA_AUDIO_AVAILABLE)
#include "stringra/audio/AudioSystem.h"
#endif
#if defined(STRINGRA_NET_AVAILABLE)
#include "stringra/net/NetworkRuntime.h"
#endif

#include <cstdio>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <imgui_impl_sdl3.h>
#include <imgui_internal.h>

#include <SDL3/SDL.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>

namespace stringra::editor {

namespace {


// ===========================================================================
// 世界 → 渲染
// ===========================================================================

glm::mat4 ComputeWorldMatrix(stringra::scene::World& world, const stringra::scene::Entity& entity) {
    return stringra::editor::ComputeEntityWorldMatrix(world, entity);
}

namespace {

// 选中描边：主 pass 之后对选中实体再提交一遍扩张外壳。
void RenderSelectionOutline(stringra::editor::EditorContext& ctx,
                            GpuResourceCache& cache,
                            float aspect) {
    if (ctx.editorWorld == nullptr || ctx.renderDevice == nullptr ||
        ctx.camera == nullptr || ctx.selection == nullptr) {
        return;
    }
    if (ctx.selection->IsEmpty() || cache.outlinePipeline == stringra::render::kInvalidPipeline) {
        return;
    }

    auto& world  = *ctx.editorWorld;
    auto& device = *ctx.renderDevice;

    stringra::render::CBPerFrame frame{};
    frame.viewProj = ctx.camera->BuildCamera().ViewProjectionMatrix(aspect);
    auto frameCb = device.CreateBuffer(
        stringra::render::BufferDesc{sizeof(frame), stringra::render::BufferUsage::Constant,
                               stringra::render::MemoryUsage::Upload, "Outline_CBPerFrame"},
        &frame);
    if (!frameCb) return;

    device.SetPipeline(cache.outlinePipeline);
    device.SetConstantBuffer(0, frameCb.value());

    for (const stringra::EntityId id : ctx.selection->All()) {
        const auto entity = world.FindByUUID(id);
        if (!entity.IsValid()) continue;
        const auto* mr = entity.Get<stringra::scene::MeshRendererComponent>();
        if (mr == nullptr) continue;

        auto* mesh = cache.GetOrLoadMesh(mr->meshUuid, entity.GetName());
        if (mesh == nullptr ||
            mesh->vertexBuffer == stringra::render::kInvalidBuffer ||
            mesh->indexBuffer == stringra::render::kInvalidBuffer ||
            mesh->indices.empty()) {
            continue;
        }

        stringra::render::CBPerObject object{};
        object.model = ComputeWorldMatrix(world, entity);
        auto objectCb = device.CreateBuffer(
            stringra::render::BufferDesc{sizeof(object), stringra::render::BufferUsage::Constant,
                                   stringra::render::MemoryUsage::Upload, "Outline_CBPerObject"},
            &object);
        if (!objectCb) continue;

        device.SetConstantBuffer(2, objectCb.value());
        device.SetVertexBuffer(mesh->vertexBuffer);
        device.SetIndexBuffer(mesh->indexBuffer, 0, stringra::render::IndexFormat::UInt32);
        device.DrawIndexed(static_cast<std::uint32_t>(mesh->indices.size()), 0, 0);
        device.DestroyBuffer(objectCb.value());
    }

    device.DestroyBuffer(frameCb.value());
}

} // namespace

stringra::render::SceneRenderer::Stats RenderWorldToCurrentTarget(
    stringra::editor::EditorContext& ctx, GpuResourceCache& cache, float aspect) {
    if (ctx.editorWorld == nullptr || ctx.renderDevice == nullptr || ctx.camera == nullptr) {
        return {};
    }
    if (cache.pipeline == stringra::render::kInvalidPipeline) return {};

    auto& world   = ctx.renderWorld != nullptr ? *ctx.renderWorld : *ctx.editorWorld;
    auto& device  = *ctx.renderDevice;

    stringra::render::SceneRenderer scene;
    scene.SetCamera(ctx.camera->BuildCamera(), aspect);
    scene.SetSampler(cache.Sampler());

    // 灯光 + 网格统一由 editor_core 提交（与 Player 共用）。
    stringra::editor::SubmitSceneDraws(world, scene, cache);

    scene.Render(device, cache.pipeline);
    const auto stats = scene.GetStats();

    // 选中描边 pass（不改主渲染路径，仅在主 pass 后追加）。
    // PIE 中编辑世界与运行时世界是两份实例，不画编辑世界描边。
    if (!ctx.playActive) {
        RenderSelectionOutline(ctx, cache, aspect);
    }

    ctx.renderDrawCalls = stats.drawCalls;
    ctx.renderTriangles = stats.triangles;
    return stats;
}

// ===========================================================================
// EditorApp
// ===========================================================================

namespace {

std::string IniPathStorage;   // ImGui io.IniFilename 需要稳定生命周期

void LoadEditorFonts() {
    ImGuiIO& io = ImGui::GetIO();
    const char* candidates[] = {
        "C:/Windows/Fonts/msyh.ttc",
        "C:/Windows/Fonts/msyhl.ttc",
        "C:/Windows/Fonts/simhei.ttf",
        "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
        "/System/Library/Fonts/PingFang.ttc",
    };

    for (const char* path : candidates) {
        if (!std::filesystem::exists(path)) continue;
        ImFontConfig config;
        config.MergeMode = false;
        if (io.Fonts->AddFontFromFileTTF(path, 16.0f, &config,
                                         io.Fonts->GetGlyphRangesChineseFull()) != nullptr) {
            STRINGRA_LOG_INFO("editor", "editor font loaded: {}", path);
            return;
        }
    }
    io.Fonts->AddFontDefault();
    STRINGRA_LOG_WARN("editor", "no CJK font found; falling back to default (Chinese glyphs missing)");
}

} // namespace

EditorApp::EditorApp(EditorOptions options) : options_(std::move(options)) {}
EditorApp::~EditorApp() { Shutdown(); }

bool EditorApp::Initialize() {
    // ---- 平台 ----
    auto platformResult = stringra::CreatePlatform();
    if (!platformResult) {
        STRINGRA_LOG_CRITICAL("editor", "platform init failed: {}", platformResult.error().message);
        return false;
    }
    platform_ = std::move(platformResult.value());

    stringra::WindowDesc windowDesc;
    windowDesc.title  = "Stringra Editor";
    windowDesc.width  = 1600;
    windowDesc.height = 900;
    auto windowResult = platform_->CreateWindow(windowDesc);
    if (!windowResult) {
        STRINGRA_LOG_CRITICAL("editor", "window creation failed: {}", windowResult.error().message);
        return false;
    }
    window_ = windowResult.value();
    platform_->SetTextInputEnabled(true);

    // ---- 渲染设备 ----
    stringra::render::RenderDeviceDesc renderDesc;
    renderDesc.backbufferWidth  = window_->GetPixelWidth();
    renderDesc.backbufferHeight = window_->GetPixelHeight();
    renderDesc.enableDebugLayer = options_.enableDebugLayer;
    renderDesc.preferWarp       = options_.preferWarp;
    const stringra::NativeWindowHandle native = window_->GetNativeHandle();
    renderDesc.nativeWindow = native.hwnd;

    auto deviceResult = stringra::render_d3d11::CreateD3D11RenderDevice(renderDesc);
    if (!deviceResult) {
        STRINGRA_LOG_CRITICAL("editor", "D3D11 device failed: {}", deviceResult.error().message);
        return false;
    }
    device_ = std::move(deviceResult.value());

    // 着色器全部使用构建期内嵌 DXBC；运行期编译开启时同时提供源码回退。
    const stringra::editor::PipelineSources pipelineSources{
        {stringra::render_d3d11::shaders::BlinnPhongVSSource(), "VS_main",
         stringra::render_d3d11::shaders::BlinnPhongVS()},
        {stringra::render_d3d11::shaders::BlinnPhongPSSource(), "PS_main",
         stringra::render_d3d11::shaders::BlinnPhongPS()},
        {stringra::render_d3d11::shaders::OutlineVSSource(), "VS_main",
         stringra::render_d3d11::shaders::OutlineVS()},
        {stringra::render_d3d11::shaders::OutlinePSSource(), "PS_main",
         stringra::render_d3d11::shaders::OutlinePS()},
    };
    if (!resources_.Initialize(*device_, pipelineSources)) return false;

    // ---- ImGui ----
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;

    IniPathStorage = stringra::editor::paths::LayoutIniPath();
    io.IniFilename = IniPathStorage.c_str();
    // 确保 ini 所在目录存在，否则 ImGui 保存布局会静默失败
    if (!IniPathStorage.empty()) {
        std::filesystem::path iniPath(IniPathStorage);
        if (iniPath.has_parent_path()) {
            std::filesystem::create_directories(iniPath.parent_path());
        }
    }

    ImGui::StyleColorsDark();
    LoadEditorFonts();

    if (!ImGui_ImplSDL3_InitForD3D(static_cast<SDL_Window*>(native.window))) {
        STRINGRA_LOG_CRITICAL("editor", "ImGui SDL3 backend init failed");
        return false;
    }
    if (!ImGui_ImplDX11_Init(static_cast<ID3D11Device*>(device_->GetNativeDevice()),
                             static_cast<ID3D11DeviceContext*>(device_->GetNativeContext()))) {
        STRINGRA_LOG_CRITICAL("editor", "ImGui DX11 backend init failed");
        return false;
    }

    platform_->SetEventCallback([](const void* nativeEvent) {
        ImGui_ImplSDL3_ProcessEvent(static_cast<const SDL_Event*>(nativeEvent));
    });

    // ---- Console ----
    consoleSink_ = std::make_shared<stringra::editor::ConsoleLogSink>();
    stringra::Log::AddSink(consoleSink_);

    // ---- 项目 / 场景 ----
    hasProject_ = false;
    if (!options_.projectPath.empty()) {
        OpenProject(options_.projectPath);
    }
    if (!hasProject_) {
        project_.SetName("Untitled");
        STRINGRA_LOG_WARN("editor", "no project loaded; using untitled in-memory project");
    }
    RefreshRecentProjects();

    // ---- 资源数据库 ----
    assetDb_ = std::make_unique<stringra::AssetDatabase>(
        hasProject_ ? project_.RootDirectory() : std::string{});
    (void)assetDb_->Rescan();
    resources_.SetAssetDatabase(assetDb_.get());

    // ---- 上下文 ----
    ctx_.editorWorld  = &world_;
    ctx_.renderDevice = device_.get();
    ctx_.selection    = &selection_;
    ctx_.camera       = &camera_;
    ctx_.project      = hasProject_ ? &project_ : nullptr;
    ctx_.console      = consoleSink_.get();
    ctx_.assets       = assetDb_.get();
    ctx_.materialLookup = [this](stringra::AssetId id) -> stringra::render::Material* {
        return resources_.GetOrLoadMaterial(id);
    };
    ctx_.textureLookup = [this](stringra::AssetId id, std::string_view entityName) {
        return resources_.GetOrLoadTexture(id, entityName);
    };
    ctx_.refreshAssets = [this] { RefreshAssets(); };
    ctx_.importFiles   = [this](const std::vector<std::string>& files) {
        ImportAssets(files);
    };
    ctx_.playAudio = [this](stringra::AssetId id) {
        if (assetDb_ == nullptr) return;
        const stringra::AssetMeta* meta = assetDb_->Find(id);
        if (meta == nullptr || meta->type != stringra::AssetType::AudioClip) {
            STRINGRA_LOG_ERROR("editor", "audio preview requires an audio asset (id={})",
                         stringra::ToHexId(id));
            return;
        }
        auto absolute = assetDb_->AbsolutePath(*meta);
        if (!absolute.ok() || meta->missing) {
            STRINGRA_LOG_ERROR("asset", "missing audio asset {} (path={})", stringra::ToHexId(id),
                         meta->sourcePath);
            return;
        }
#if defined(STRINGRA_AUDIO_AVAILABLE)
        if (!EnsurePreviewAudio()) {
            STRINGRA_LOG_WARN("editor", "audio preview unavailable: {}",
                        previewAudio_ ? previewAudio_->LastError() : "no audio device");
            return;
        }
        previewAudio_->StopPreview();
        auto played = previewAudio_->PlayOneShot(id);
        if (!played.ok()) {
            STRINGRA_LOG_ERROR("editor", "audio preview failed: {}", played.error().message);
        } else {
            STRINGRA_LOG_INFO("editor", "audio preview: {}", meta->sourcePath);
        }
#else
        STRINGRA_LOG_WARN("editor", "audio preview requires an audio-enabled build: {}",
                    meta->sourcePath);
#endif
    };
    ctx_.stopAudio = [this] {
#if defined(STRINGRA_AUDIO_AVAILABLE)
        if (previewAudio_) previewAudio_->StopPreview();
#endif
    };

    // M6：命令栈 + PIE 控制
    ctx_.commands = &commandStack_;
    ctx_.onPlay   = [this] { PlayInEditor(); };
    ctx_.onPause  = [this] { PausePlay(); };
    ctx_.onStop   = [this] { StopPlay(); };

    // M7：物理调试绘制开关（Viewport 工具条/菜单共用）。
    ctx_.showPhysicsDebug = false;
    ctx_.setPhysicsDebugDraw = [this](bool enabled) {
        ctx_.showPhysicsDebug = enabled;
        pie_.SetPhysicsDebugDraw(enabled);
    };

    LoadDefaultScene();

    // M9：网络运行时（Network 面板控制；PIE 运行时世界作为复制目标）。
#if defined(STRINGRA_NET_AVAILABLE)
    network_ = std::make_unique<stringra::net::NetworkRuntime>();
    ctx_.network = network_.get();
    ctx_.netHost = [this](const std::string& address, std::uint16_t port) {
        if (!pie_.IsActive() || pie_.RuntimeWorld() == nullptr) {
            ctx_.statusMessage = "Start Play (PIE) before hosting";
            return false;
        }
        stringra::net::NetworkConfig config;
        config.address = address;
        config.port = port;
        if (!network_->StartServer(*pie_.RuntimeWorld(), config)) {
            ctx_.statusMessage = "Host failed: " + network_->LastError();
            return false;
        }
        ctx_.statusMessage = "Server listening on port " +
                             std::to_string(network_->Status().port);
        return true;
    };
    ctx_.netJoin = [this](const std::string& address, std::uint16_t port) {
        if (!pie_.IsActive() || pie_.RuntimeWorld() == nullptr) {
            ctx_.statusMessage = "Start Play (PIE) before joining";
            return false;
        }
        stringra::net::NetworkConfig config;
        config.address = address.empty() ? "127.0.0.1" : address;
        config.port = port;
        if (!network_->StartClient(*pie_.RuntimeWorld(), config)) {
            ctx_.statusMessage = "Join failed: " + network_->LastError();
            return false;
        }
        ctx_.statusMessage = "Connecting to " + config.address + ":" +
                             std::to_string(config.port);
        return true;
    };
    ctx_.netStop = [this] {
        network_->Stop();
        ctx_.statusMessage = "Network stopped";
    };
#endif

    // ---- 面板 ----
    auto menuBar = std::make_unique<stringra::editor::MenuBarPanel>();
    auto hierarchy = std::make_unique<stringra::editor::HierarchyPanel>();
    auto viewport = std::make_unique<stringra::editor::ViewportPanel>();
    auto inspector = std::make_unique<stringra::editor::InspectorPanel>();
    auto consolePanel = std::make_unique<stringra::editor::ConsolePanel>();
    auto stats = std::make_unique<stringra::editor::StatsPanel>();
    auto networkPanel = std::make_unique<stringra::editor::NetworkPanel>();
    auto assets = std::make_unique<stringra::editor::AssetBrowserPanel>();

    viewport->SetResources(&resources_);

    menuBar->onNewScene     = [this] { RequestNewScene(); };
    menuBar->onLoadScene    = [this] { RequestOpenScene(); };
    menuBar->onSaveScene    = [this] { SaveScene(); };
    menuBar->onSaveSceneAs  = [this] { RequestSaveAs(); };
    menuBar->onOpenProject  = [this] { RequestOpenProject(); };
    menuBar->recentProjects = &recentProjects_;
    menuBar->onOpenRecentProject = [this](const std::string& path) {
        // 项目切换后重载默认场景，Asset Browser/场景路径随之刷新。
        RequestOpenProject(path);
    };
    menuBar->onResetLayout  = [this] { RequestResetLayout(); };
    menuBar->onExit         = [this] { RequestExit(); };
    menuBar->onPlay         = [this] { PlayInEditor(); };
    menuBar->onPause        = [this] { PausePlay(); };
    menuBar->onStop         = [this] { StopPlay(); };
    menuBar->onBuildAndReloadModule = [this] { BuildAndReloadModule(); };
    menuBar->onWriteStats = [this] { WriteStats(); };

    for (auto* panel : {static_cast<IEditorPanel*>(hierarchy.get()),
                        static_cast<IEditorPanel*>(viewport.get()),
                        static_cast<IEditorPanel*>(inspector.get()),
                        static_cast<IEditorPanel*>(consolePanel.get()),
                        static_cast<IEditorPanel*>(stats.get()),
                        static_cast<IEditorPanel*>(networkPanel.get()),
                        static_cast<IEditorPanel*>(assets.get())}) {
        menuBar->panelToggles.emplace_back(panel->GetName(), &panel->Visibility());
    }

    panels_.push_back(std::move(menuBar));
    panels_.push_back(std::move(hierarchy));
    panels_.push_back(std::move(viewport));
    panels_.push_back(std::move(inspector));
    panels_.push_back(std::move(consolePanel));
    panels_.push_back(std::move(stats));
    panels_.push_back(std::move(networkPanel));
    panels_.push_back(std::move(assets));

    for (auto& panel : panels_) {
        if (panel->GetName() == std::string_view("Hierarchy")) {
            hierarchyPanel_ = static_cast<stringra::editor::HierarchyPanel*>(panel.get());
        } else if (panel->GetName() == std::string_view("Viewport")) {
            viewportPanel_ = static_cast<stringra::editor::ViewportPanel*>(panel.get());
        }
    }

    STRINGRA_LOG_INFO("editor", "editor initialized (backend={})", device_->GetBackendName());
    return true;
}

void EditorApp::Shutdown() {
#if defined(STRINGRA_AUDIO_AVAILABLE)
    previewAudio_.reset();
#endif
    pie_.Stop();
    if (device_ == nullptr && platform_ == nullptr) return;

    if (consoleSink_) {
        // 日志 sink 生命周期由 Log 持有 shared_ptr，无需显式移除
        consoleSink_.reset();
    }

    panels_.clear();

    if (ImGui::GetCurrentContext() != nullptr) {
        ImGui_ImplDX11_Shutdown();
        ImGui_ImplSDL3_Shutdown();
        ImGui::DestroyContext();
    }

    resources_.Shutdown(*device_);
    device_.reset();
    window_ = nullptr;
    platform_.reset();
}

// ---------------------------------------------------------------------------
// 布局
// ---------------------------------------------------------------------------

void EditorApp::BuildDefaultLayout(unsigned dockspaceId) {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::DockBuilderRemoveNode(dockspaceId);
    ImGui::DockBuilderAddNode(dockspaceId, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(dockspaceId, viewport->WorkSize);

    ImGuiID main = dockspaceId;
    ImGuiID left = ImGui::DockBuilderSplitNode(main, ImGuiDir_Left, 0.22f, nullptr, &main);
    ImGuiID leftBottom = ImGui::DockBuilderSplitNode(left, ImGuiDir_Down, 0.35f, nullptr, &left);
    ImGuiID right = ImGui::DockBuilderSplitNode(main, ImGuiDir_Right, 0.26f, nullptr, &main);
    ImGuiID bottom = ImGui::DockBuilderSplitNode(main, ImGuiDir_Down, 0.28f, nullptr, &main);

    ImGui::DockBuilderDockWindow("Hierarchy", left);
    ImGui::DockBuilderDockWindow("Asset Browser", leftBottom);
    ImGui::DockBuilderDockWindow("Inspector", right);
    ImGui::DockBuilderDockWindow("Stats", right);
    ImGui::DockBuilderDockWindow("Network", right);
    ImGui::DockBuilderDockWindow("Console", bottom);
    ImGui::DockBuilderDockWindow("Viewport", main);

    ImGui::DockBuilderFinish(dockspaceId);
}

void EditorApp::DrawDockspace() {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::SetNextWindowViewport(viewport->ID);

    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus |
        ImGuiWindowFlags_NoDocking;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::Begin("##Dockspace", nullptr, flags);
    ImGui::PopStyleVar(3);

    const ImGuiID dockspaceId = ImGui::GetID("EditorDockspace");
    if (resetLayoutRequested_ || layoutDockspaceId_ != dockspaceId) {
        BuildDefaultLayout(dockspaceId);
        layoutDockspaceId_ = dockspaceId;
        resetLayoutRequested_ = false;
        STRINGRA_LOG_INFO("editor", "default dock layout rebuilt");
    }

    ImGui::DockSpace(dockspaceId, ImVec2(0.0f, 0.0f), ImGuiDockNodeFlags_None);
    ImGui::End();
}

// ---------------------------------------------------------------------------
// 相机输入
// ---------------------------------------------------------------------------

void EditorApp::UpdateCameraInput(float dt) {
    if (platform_ == nullptr || window_ == nullptr) return;

    const stringra::InputState& state = platform_->Input().GetState();
    bool viewportHovered = viewportFocused_;

    stringra::editor::CameraInputState in;
    in.rightMouseDown  = state.mouseDown[static_cast<std::size_t>(stringra::MouseButton::Right)];
    in.middleMouseDown = state.mouseDown[static_cast<std::size_t>(stringra::MouseButton::Middle)];
    in.leftMouseDown   = state.mouseDown[static_cast<std::size_t>(stringra::MouseButton::Left)];
    in.altDown         = state.keysDown[static_cast<std::size_t>(stringra::Key::Alt)];
    in.shiftDown       = state.keysDown[static_cast<std::size_t>(stringra::Key::Shift)];

    in.mouseDeltaX = state.mouseDeltaX;
    in.mouseDeltaY = state.mouseDeltaY;
    in.scrollDelta = state.scrollDeltaY;

    in.keyW = state.keysDown[static_cast<std::size_t>(stringra::Key::W)];
    in.keyA = state.keysDown[static_cast<std::size_t>(stringra::Key::A)];
    in.keyS = state.keysDown[static_cast<std::size_t>(stringra::Key::S)];
    in.keyD = state.keysDown[static_cast<std::size_t>(stringra::Key::D)];
    in.keyQ = state.keysDown[static_cast<std::size_t>(stringra::Key::Q)];
    in.keyE = state.keysDown[static_cast<std::size_t>(stringra::Key::E)];
    in.keyFPressed = state.keysPressed[static_cast<std::size_t>(stringra::Key::F)];

    // F 聚焦：选中实体，否则原点
    if (in.keyFPressed && viewportHovered) {
        stringra::editor::Aabb bounds;
        if (ctx_.editorWorld != nullptr && !selection_.IsEmpty()) {
            const auto entity = ctx_.editorWorld->FindByUUID(selection_.Primary());
            if (entity.IsValid()) {
                glm::vec3 center{0.0f};
                glm::vec3 half{0.5f};
                const glm::mat4 world = ComputeWorldMatrix(*ctx_.editorWorld, entity);
                center = glm::vec3(world[3]);
                const auto* t = entity.Get<stringra::scene::TransformComponent>();
                if (t != nullptr) half = glm::abs(t->scale) * 0.5f;
                bounds.min = center - half;
                bounds.max = center + half;
            }
        }
        camera_.FocusOn(bounds);
    }

    if (!viewportHovered) {
        in.mouseDeltaX = 0.0f;
        in.mouseDeltaY = 0.0f;
        in.scrollDelta = 0.0f;
        in.keyW = in.keyA = in.keyS = in.keyD = in.keyQ = in.keyE = false;
        in.keyFPressed = false;
        in.rightMouseDown = in.middleMouseDown = in.leftMouseDown = false;
    }

    camera_.OnInput(in, dt);
}

// ---------------------------------------------------------------------------
// 场景操作
// ---------------------------------------------------------------------------

void EditorApp::NewScene() {
    StopPlay();
    commandStack_.Clear();
    world_ = stringra::scene::World{};
    selection_.Clear();
    sceneAbsolutePath_.clear();
    ctx_.scenePath.clear();
    ctx_.sceneDirty = false;
    ctx_.sceneVersion++;
    BuildSampleScene();
    STRINGRA_LOG_INFO("editor", "new scene created");
}

void EditorApp::BuildSampleScene() {
    // 默认方向光
    auto light = world_.CreateEntity("Directional Light");
    light.Add<stringra::scene::TransformComponent>();
    auto& dl = light.Add<stringra::scene::DirectionalLightComponent>();
    dl.direction = glm::vec3(-0.5f, -1.0f, 0.3f);
    dl.color     = glm::vec3(1.0f, 0.95f, 0.85f);
    dl.intensity = 1.2f;

    // 地面
    const BuiltinMeshInfo* plane = FindBuiltinMesh("Plane");
    if (plane != nullptr) {
        auto ground = world_.CreateEntity("Ground");
        auto& t = ground.Add<stringra::scene::TransformComponent>();
        t.position = glm::vec3(0.0f, -0.01f, 0.0f);
        auto& mr = ground.Add<stringra::scene::MeshRendererComponent>();
        mr.meshUuid = plane->id;
        mr.materialUuid = plane->id;
    }

    // 立方体
    const BuiltinMeshInfo* cube = FindBuiltinMesh("Cube");
    if (cube != nullptr) {
        auto entity = world_.CreateEntity("Cube");
        auto& t = entity.Add<stringra::scene::TransformComponent>();
        t.position = glm::vec3(-2.0f, 0.5f, 0.0f);
        auto& mr = entity.Add<stringra::scene::MeshRendererComponent>();
        mr.meshUuid = cube->id;
        mr.materialUuid = cube->id;
    }

    // 球
    const BuiltinMeshInfo* sphere = FindBuiltinMesh("Sphere");
    if (sphere != nullptr) {
        auto entity = world_.CreateEntity("Sphere");
        auto& t = entity.Add<stringra::scene::TransformComponent>();
        t.position = glm::vec3(2.0f, 0.6f, 0.0f);
        auto& mr = entity.Add<stringra::scene::MeshRendererComponent>();
        mr.meshUuid = sphere->id;
        mr.materialUuid = sphere->id;
    }

    // 点光
    auto point = world_.CreateEntity("Point Light");
    auto& pt = point.Add<stringra::scene::TransformComponent>();
    pt.position = glm::vec3(3.0f, 2.5f, 2.0f);
    auto& pl = point.Add<stringra::scene::PointLightComponent>();
    pl.color     = glm::vec3(1.0f, 0.6f, 0.3f);
    pl.intensity = 8.0f;
    pl.range     = 15.0f;

    // 相机实体（编辑器用自己的相机渲染，这里作为场景资产占位）
    auto cameraEntity = world_.CreateEntity("Main Camera");
    auto& ct = cameraEntity.Add<stringra::scene::TransformComponent>();
    ct.position = glm::vec3(0.0f, 4.0f, 10.0f);
    cameraEntity.Add<stringra::scene::CameraComponent>();
}

void EditorApp::OpenProject(std::string_view path) {
    auto projectResult = stringra::editor::Project::Load(path);
    if (!projectResult) {
        STRINGRA_LOG_ERROR("editor", "open project failed: {}", projectResult.error().message);
        return;
    }
    project_    = std::move(projectResult.value());
    hasProject_ = true;
    ctx_.project = &project_;
    stringra::editor::PushRecentProject(project_.FilePath());
    RefreshRecentProjects();

    // 切换项目后重建资源索引与 GPU 缓存（旧资产 ID 不应继续命中）。
    if (assetDb_ != nullptr) {
        assetDb_->SetProjectRoot(project_.RootDirectory());
        (void)assetDb_->Rescan();
        resources_.SetAssetDatabase(assetDb_.get());
        if (device_ != nullptr) resources_.ClearAssetCache(*device_);
        ctx_.assets = assetDb_.get();
    }
    STRINGRA_LOG_INFO("editor", "project opened: {} ({})", project_.Name(), project_.RootDirectory());
}

void EditorApp::RefreshRecentProjects() {
    recentProjects_ = stringra::editor::LoadRecentProjects();
}

void EditorApp::RefreshAssets() {
    if (assetDb_ == nullptr) return;
    auto scan = assetDb_->Rescan();
    if (!scan.ok()) {
        STRINGRA_LOG_ERROR("asset", "asset rescan failed: {}", scan.error().message);
        return;
    }
    if (device_ != nullptr) resources_.ClearAssetCache(*device_);
    STRINGRA_LOG_INFO("asset", "asset browser refreshed: {} assets", assetDb_->All().size());
}

void EditorApp::ImportAssets(const std::vector<std::string>& files) {
    if (assetDb_ == nullptr) return;
    for (const std::string& path : files) {
        auto imported = assetDb_->ImportFile(path);
        if (!imported.ok()) {
            STRINGRA_LOG_ERROR("asset", "import failed '{}': {}", path, imported.error().message);
            continue;
        }
        if (device_ != nullptr) resources_.EvictAsset(*device_, imported.value().id);
        STRINGRA_LOG_INFO("asset", "imported {} as {} ({})", imported.value().sourcePath,
                    ToString(imported.value().type), ToHexId(imported.value().id));
    }
}

void EditorApp::LoadDefaultScene() {
    StopPlay();
    commandStack_.Clear();
    world_ = stringra::scene::World{};
    selection_.Clear();
    camera_.Reset();
    sceneAbsolutePath_.clear();

    // 决定要加载的场景：命令行 --scene 优先，其次项目 defaultScene
    std::string relative;
    std::string absolute;
    if (!options_.scenePath.empty()) {
        absolute = options_.scenePath;
        relative = stringra::GetFileName(absolute);
    } else if (hasProject_ && !project_.DefaultScene().empty()) {
        relative = project_.DefaultScene();
        if (auto resolved = project_.Resolve(relative)) absolute = resolved.value();
    }

    if (!absolute.empty() && std::filesystem::exists(absolute)) {
        auto loadResult = stringra::scene::LoadScene(world_, absolute);
        if (!loadResult) {
            STRINGRA_LOG_ERROR("editor", "scene load failed: {} ({})",
                         loadResult.error().message, absolute);
            BuildSampleScene();
            ctx_.scenePath.clear();
            ctx_.sceneDirty = true;
        } else {
            sceneAbsolutePath_ = stringra::NormalizePath(absolute);
            ctx_.scenePath     = relative;
            ctx_.sceneDirty    = false;
            STRINGRA_LOG_INFO("editor", "scene loaded: {}", sceneAbsolutePath_);
        }
    } else {
        BuildSampleScene();
        ctx_.scenePath  = "Untitled";
        ctx_.sceneDirty = false;
    }
    ctx_.sceneVersion++;
}

bool EditorApp::SaveCurrentScene() {
    std::string target = sceneAbsolutePath_;
    if (target.empty()) {
        if (hasProject_) {
            target = stringra::JoinPath(project_.RootDirectory(), "scenes/main.sgrscene.json");
        } else {
            target = stringra::JoinPath(".", "scenes/main.sgrscene.json");
        }
    }

    auto saveResult = stringra::scene::SaveScene(world_, target);
    if (!saveResult) {
        STRINGRA_LOG_ERROR("editor", "scene save failed: {}", saveResult.error().message);
        ctx_.statusMessage = "Save failed: " + saveResult.error().message;
        return false;
    }
    sceneAbsolutePath_ = stringra::NormalizePath(target);
    ctx_.scenePath     = stringra::GetFileName(sceneAbsolutePath_);
    ctx_.sceneDirty    = false;
    STRINGRA_LOG_INFO("editor", "scene saved: {}", sceneAbsolutePath_);
    ctx_.statusMessage = "Scene saved";
    return true;
}

void EditorApp::SaveScene() {
    SaveCurrentScene();
}

void EditorApp::SaveSceneAs(std::string_view path) {
    if (path.empty()) return;
    std::string resolved(path);
    if (hasProject_ && std::filesystem::path(path).is_relative()) {
        if (auto joined = project_.Resolve(std::string(path))) resolved = joined.value();
    }
    sceneAbsolutePath_ = stringra::NormalizePath(resolved);
    SaveCurrentScene();
}

void EditorApp::OpenScene(std::string_view path) {
    if (path.empty()) return;
    std::string resolved(path);
    if (hasProject_ && std::filesystem::path(path).is_relative()) {
        if (auto joined = project_.Resolve(std::string(path))) resolved = joined.value();
    }
    resolved = stringra::NormalizePath(resolved);

    // 先加载到临时世界：坏 JSON 不破坏当前场景（AC-23）。
    stringra::scene::World loaded;
    auto loadResult = stringra::scene::LoadScene(loaded, resolved);
    if (!loadResult) {
        STRINGRA_LOG_ERROR("editor", "scene open failed: {} ({})",
                     loadResult.error().message, resolved);
        ctx_.statusMessage = "Open scene failed: " + loadResult.error().message;
        return;
    }

    StopPlay();
    commandStack_.Clear();
    world_ = std::move(loaded);
    selection_.Clear();
    camera_.Reset();
    sceneAbsolutePath_ = resolved;
    ctx_.scenePath     = stringra::GetFileName(resolved);
    ctx_.sceneDirty    = false;
    ctx_.sceneVersion++;
    STRINGRA_LOG_INFO("editor", "scene opened: {}", resolved);
    ctx_.statusMessage = "Scene opened";
}

void EditorApp::RequestNewScene() {
    if (ctx_.sceneDirty) {
        PromptUnsaved(PendingAction::NewScene);
        return;
    }
    pendingAction_ = PendingAction::NewScene;
    ExecutePendingAction();
}

void EditorApp::RequestOpenScene() {
    openScenePathBuffer_ = sceneAbsolutePath_;
    openScenePopup_ = true;
}

void EditorApp::RequestOpenProject(std::string_view path) {
    if (path.empty()) {
        if (ctx_.sceneDirty) {
            pendingAction_ = PendingAction::OpenProject;
            pendingPath_.clear();
            unsavedPopupRequested_ = true;
        } else {
            openProjectPopup_ = true;
        }
        return;
    }
    if (ctx_.sceneDirty) {
        pendingAction_ = PendingAction::OpenProject;
        pendingPath_ = std::string(path);
        unsavedPopupRequested_ = true;
        return;
    }
    pendingAction_ = PendingAction::OpenProject;
    pendingPath_ = std::string(path);
    ExecutePendingAction();
}

void EditorApp::RequestExit() {
    if (ctx_.sceneDirty) {
        PromptUnsaved(PendingAction::Exit);
        return;
    }
    quitRequested_ = true;
}

void EditorApp::RequestSaveAs() {
    saveAsPathBuffer_ = sceneAbsolutePath_;
    saveAsPopup_ = true;
}

void EditorApp::PromptUnsaved(PendingAction action) {
    pendingAction_ = action;
    unsavedPopupRequested_ = true;
}

void EditorApp::ExecutePendingAction() {
    const PendingAction action = pendingAction_;
    pendingAction_ = PendingAction::None;
    const std::string path = pendingPath_;
    pendingPath_.clear();

    switch (action) {
        case PendingAction::NewScene:
            NewScene();
            break;
        case PendingAction::OpenScene:
            OpenScene(path);
            break;
        case PendingAction::OpenProject:
            if (path.empty()) {
                openProjectPopup_ = true;
            } else {
                OpenProject(path);
                LoadDefaultScene();
            }
            break;
        case PendingAction::Exit:
            quitRequested_ = true;
            break;
        case PendingAction::None:
            break;
    }
}

void EditorApp::PlayInEditor() {
    if (pie_.IsActive()) {
        if (pie_.IsPaused()) pie_.Resume();
        return;
    }

    stringra::editor::PieOptions options;
    options.nullAudio      = false;
    options.physicsDebug   = ctx_.showPhysicsDebug;
    options.moduleDirectory = ModuleDirectory();
#if defined(STRINGRA_NET_AVAILABLE)
    options.network = network_.get();
#endif
    options.resolveClip = [this](stringra::AssetId id) -> std::string {
        if (assetDb_ == nullptr) return {};
        const stringra::AssetMeta* meta = assetDb_->Find(id);
        if (meta == nullptr || meta->missing) return {};
        auto absolute = assetDb_->AbsolutePath(*meta);
        return absolute.ok() ? absolute.value() : std::string{};
    };

    std::string error;
    if (!pie_.Start(world_, options, &error)) {
        STRINGRA_LOG_WARN("editor", "cannot start PIE: {}", error);
        ctx_.statusMessage = "Play failed: " + error;
        return;
    }
    pie_.SetPhysicsDebugDraw(ctx_.showPhysicsDebug);
    ctx_.playActive  = true;
    ctx_.playPaused  = false;
    ctx_.renderWorld = pie_.RuntimeWorld();
    ctx_.statusMessage = "Playing";
}

void EditorApp::WriteStats() {
    const std::size_t entities =
        ctx_.editorWorld != nullptr ? ctx_.editorWorld->EntityCount() : 0;
    STRINGRA_LOG_INFO("stat",
                "fps={:.1f} p95={:.2f}ms drawCalls={} triangles={} entities={} "
                "physicsBodies={} audioVoices={} logicInstances={} play={}",
                lastFps_, lastFrameP95Ms_, ctx_.renderDrawCalls, ctx_.renderTriangles,
                entities, ctx_.runtimePhysicsBodies, ctx_.runtimeAudioVoices,
                ctx_.runtimeLogicInstances, ctx_.playActive ? 1 : 0);
    ctx_.statusMessage = "Stats written to log";
}

std::string EditorApp::ModuleDirectory() const {
    if (!hasProject_) return {};
    return stringra::JoinPath(project_.RootDirectory(), "Library/Modules");
}

bool EditorApp::EnsurePreviewAudio() {
#if defined(STRINGRA_AUDIO_AVAILABLE)
    if (previewAudio_ != nullptr) return previewAudio_->IsValid();

    stringra::audio::AudioSystem::Desc desc;
    desc.nullDevice = false;
    desc.resolveClip = [this](stringra::AssetId id) -> std::string {
        if (assetDb_ == nullptr) return {};
        const stringra::AssetMeta* meta = assetDb_->Find(id);
        if (meta == nullptr || meta->missing) return {};
        auto absolute = assetDb_->AbsolutePath(*meta);
        return absolute.ok() ? absolute.value() : std::string{};
    };
    previewAudio_ = std::make_unique<stringra::audio::AudioSystem>(world_, desc);
    return previewAudio_->IsValid();
#else
    return false;
#endif
}

void EditorApp::BuildAndReloadModule() {
    if (!hasProject_) {
        STRINGRA_LOG_WARN("editor", "build module requires an open project");
        ctx_.statusMessage = "Build failed: no project";
        return;
    }

    namespace fs = std::filesystem;
    const fs::path modulesRoot = fs::path(project_.RootDirectory()) / "modules";
    std::vector<std::string> moduleNames;
    if (fs::is_directory(modulesRoot)) {
        for (const auto& entry : fs::directory_iterator(modulesRoot)) {
            if (!entry.is_directory()) continue;
            if (!fs::exists(entry.path() / "CMakeLists.txt")) continue;
            moduleNames.push_back(entry.path().filename().string());
        }
    }
    std::sort(moduleNames.begin(), moduleNames.end());
    if (moduleNames.empty()) {
        STRINGRA_LOG_ERROR("editor", "no module sources under {}", modulesRoot.string());
        ctx_.statusMessage = "Build failed: no modules";
        return;
    }

    const std::size_t stampSeed = static_cast<std::size_t>(
        std::chrono::system_clock::now().time_since_epoch().count());
    std::vector<std::pair<std::string, std::string>> staged;  // name -> library path

    for (const std::string& moduleName : moduleNames) {
        const std::string sourceDir = (modulesRoot / moduleName).string();
        const std::string buildDir =
            stringra::JoinPath(project_.RootDirectory(), "Library/ModuleBuild/" + moduleName);
        fs::create_directories(buildDir);

        const std::string configure =
            "cmake -S \"" + sourceDir + "\" -B \"" + buildDir +
            "\" -G Ninja -DCMAKE_BUILD_TYPE=Release";
        auto configured = stringra::RunProcessCapture(configure);
        if (!configured.ok()) {
            STRINGRA_LOG_ERROR("editor", "module configure failed: {}", configured.error().message);
            ctx_.statusMessage = "Build failed: cannot start cmake";
            return;
        }
        if (configured.value().exitCode != 0) {
            STRINGRA_LOG_ERROR("editor", "module '{}' configure failed:\n{}", moduleName,
                         configured.value().output);
            ctx_.statusMessage = "Build failed: configure error";
            return;
        }

        auto built = stringra::RunProcessCapture(
            "cmake --build \"" + buildDir + "\" --config Release");
        if (!built.ok()) {
            STRINGRA_LOG_ERROR("editor", "module build failed: {}", built.error().message);
            ctx_.statusMessage = "Build failed: cannot start cmake";
            return;
        }
        if (built.value().exitCode != 0) {
            STRINGRA_LOG_ERROR("editor", "module '{}' build failed:\n{}", moduleName,
                         built.value().output);
            ctx_.statusMessage = "Build failed: compile error";
            return;
        }

#if defined(_WIN32)
        const std::string modulePrefix = moduleName;
        const std::string extension = ".dll";
#elif defined(__APPLE__)
        const std::string modulePrefix = "lib" + moduleName;
        const std::string extension = ".dylib";
#else
        const std::string modulePrefix = "lib" + moduleName;
        const std::string extension = ".so";
#endif
        const std::string libraryName = modulePrefix + extension;

        std::string builtLibrary;
        for (const auto& entry : fs::recursive_directory_iterator(buildDir)) {
            if (entry.is_regular_file() &&
                entry.path().filename().string() == libraryName) {
                builtLibrary = entry.path().string();
                break;
            }
        }
        if (builtLibrary.empty()) {
            STRINGRA_LOG_ERROR("editor", "module '{}' produced no {} under {}", moduleName,
                         libraryName, buildDir);
            ctx_.statusMessage = "Build failed: library not found";
            return;
        }

        // Windows 无法覆盖已加载的 DLL：每次构建写入带时间戳的新文件，
        // LogicSystem 会按"前缀匹配 + 最新修改时间"选择版本。
        const std::string stagedName =
            modulePrefix + "_" + std::to_string(stampSeed) + extension;
        const std::string targetDir = ModuleDirectory();
        fs::create_directories(targetDir);
        const std::string target = stringra::JoinPath(targetDir, stagedName);
        try {
            fs::copy_file(builtLibrary, target, fs::copy_options::overwrite_existing);
        } catch (const std::exception& ex) {
            STRINGRA_LOG_ERROR("editor", "module copy failed: {}", ex.what());
            ctx_.statusMessage = "Build failed: copy error";
            return;
        }
        STRINGRA_LOG_INFO("editor", "module built: {}", target);
        staged.emplace_back(moduleName, target);
    }

    if (pie_.IsActive()) {
        for (const auto& [name, library] : staged) {
            std::string reloadError;
            if (!pie_.ReloadLogicModule(name, library, &reloadError)) {
                STRINGRA_LOG_ERROR("editor", "module '{}' reload failed (old module kept): {}",
                             name, reloadError);
                ctx_.statusMessage = "Reload failed: " + reloadError;
                return;
            }
        }
        ctx_.statusMessage = "Modules reloaded";
    } else {
        ctx_.statusMessage = "Modules built (Play to load)";
    }
}

void EditorApp::PausePlay() {
    if (!pie_.IsActive()) return;
    if (pie_.IsPaused()) {
        pie_.Resume();
        ctx_.playPaused = false;
        ctx_.statusMessage = "Playing";
    } else {
        pie_.Pause();
        ctx_.playPaused = true;
        ctx_.statusMessage = "Paused";
    }
}

void EditorApp::StopPlay() {
    pie_.Stop();
#if defined(STRINGRA_NET_AVAILABLE)
    if (network_ != nullptr) network_->Stop();
#endif
    ctx_.renderWorld = nullptr;
    ctx_.playActive  = false;
    ctx_.playPaused  = false;
    ctx_.runtimePhysicsBodies  = 0;
    ctx_.runtimeAudioVoices    = 0;
    ctx_.runtimeLogicInstances = 0;
    ctx_.physicsDebugLines.clear();
}

void EditorApp::DeleteSelected() {
    if (ctx_.playActive || ctx_.editorWorld == nullptr) return;

    const auto selected = selection_.All();
    if (selected.empty()) return;

    // 只删除最上层选中实体，避免父子重复销毁。
    std::vector<stringra::EntityId> roots;
    for (const auto id : selected) {
        auto entity = world_.FindByUUID(id);
        if (!entity.IsValid()) continue;
        bool ancestorSelected = false;
        auto parent = world_.GetParent(entity);
        while (parent.IsValid()) {
            if (selection_.IsSelected(parent.uuid)) {
                ancestorSelected = true;
                break;
            }
            parent = world_.GetParent(parent);
        }
        if (!ancestorSelected) roots.push_back(id);
    }
    if (roots.empty()) return;

    nlohmann::json snapshot;
    auto snapshotResult = stringra::scene::EntitiesToJSON(world_, roots, snapshot);
    if (!snapshotResult.ok()) {
        STRINGRA_LOG_ERROR("editor", "delete snapshot failed: {}", snapshotResult.error().message);
        return;
    }
    commandStack_.Execute(
        ctx_, std::make_unique<stringra::editor::DeleteEntitiesCommand>(
                  std::move(snapshot), roots, selected));
    ctx_.sceneVersion++;
}

void EditorApp::DuplicateSelected() {
    if (ctx_.playActive) return;
    if (hierarchyPanel_ != nullptr) hierarchyPanel_->DuplicateSelected(ctx_);
}

void EditorApp::RequestRenameSelected() {
    if (ctx_.playActive) return;
    auto id = selection_.Primary();
    if (id == stringra::kInvalidEntityId) return;
    auto entity = world_.FindByUUID(id);
    if (!entity.IsValid()) return;
    renameTarget_ = id;
    renameBuffer_ = std::string(entity.GetName());
    renamePopup_ = true;
}

// ---------------------------------------------------------------------------
// 主循环
// ---------------------------------------------------------------------------

void EditorApp::ProcessShortcuts() {
    ImGuiIO& io = ImGui::GetIO();
    if (io.WantTextInput) return;
    if (ImGui::GetTopMostPopupModal() != nullptr) return;

    const bool ctrl  = io.KeyCtrl;
    const bool shift = io.KeyShift;

    if (ctrl && !shift && ImGui::IsKeyPressed(ImGuiKey_N, false)) {
        RequestNewScene();
        return;
    }
    if (ctrl && shift && ImGui::IsKeyPressed(ImGuiKey_F, false)) {
        WriteStats();
        return;
    }
    if (ctrl && !shift && ImGui::IsKeyPressed(ImGuiKey_O, false)) {
        RequestOpenScene();
        return;
    }
    if (ctrl && shift && ImGui::IsKeyPressed(ImGuiKey_S, false)) {
        RequestSaveAs();
        return;
    }
    if (ctrl && !shift && ImGui::IsKeyPressed(ImGuiKey_S, false)) {
        SaveScene();
        return;
    }
    if (ctrl && !shift && ImGui::IsKeyPressed(ImGuiKey_Z, false)) {
        if (!ctx_.playActive) commandStack_.Undo(ctx_);
        return;
    }
    if (ctrl && !shift && ImGui::IsKeyPressed(ImGuiKey_Y, false)) {
        if (!ctx_.playActive) commandStack_.Redo(ctx_);
        return;
    }
    if (ctrl && !shift && ImGui::IsKeyPressed(ImGuiKey_D, false)) {
        DuplicateSelected();
        return;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Delete, false)) {
        DeleteSelected();
        return;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_F2, false)) {
        RequestRenameSelected();
        return;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_F5, false)) {
        PlayInEditor();
        return;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_F6, false)) {
        PausePlay();
        return;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_F7, false)) {
        StopPlay();
    }
}

void EditorApp::DrawEditorModals() {
    // ---- 未保存提示（AC-24）----
    if (unsavedPopupRequested_) {
        ImGui::OpenPopup("Unsaved Changes");
        unsavedPopupRequested_ = false;
    }
    if (ImGui::BeginPopupModal("Unsaved Changes", nullptr,
                               ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted("The current scene has unsaved changes.");
        ImGui::TextDisabled("Do you want to save before continuing?");
        ImGui::Separator();

        if (ImGui::Button("Save")) {
            if (SaveCurrentScene()) {
                ImGui::CloseCurrentPopup();
                ExecutePendingAction();
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Don't Save")) {
            ImGui::CloseCurrentPopup();
            ExecutePendingAction();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) {
            ImGui::CloseCurrentPopup();
            pendingAction_ = PendingAction::None;
            pendingPath_.clear();
            ctx_.statusMessage = "Canceled";
            if (window_ != nullptr) window_->ClearCloseRequest();
        }
        ImGui::EndPopup();
    }

    // ---- 打开场景（Ctrl+O）----
    if (openScenePopup_) {
        ImGui::OpenPopup("Open Scene");
        openScenePopup_ = false;
    }
    if (ImGui::BeginPopupModal("Open Scene", nullptr,
                               ImGuiWindowFlags_AlwaysAutoResize)) {
        char buffer[512];
        std::snprintf(buffer, sizeof(buffer), "%s", openScenePathBuffer_.c_str());
        ImGui::SetNextItemWidth(420.0f);
        if (ImGui::InputText("Path", buffer, sizeof(buffer))) {
            openScenePathBuffer_ = buffer;
        }
        if (ImGui::Button("Open")) {
            const std::string path = openScenePathBuffer_;
            ImGui::CloseCurrentPopup();
            if (!path.empty()) {
                if (ctx_.sceneDirty) {
                    pendingPath_ = path;
                    PromptUnsaved(PendingAction::OpenScene);
                } else {
                    pendingAction_ = PendingAction::OpenScene;
                    pendingPath_ = path;
                    ExecutePendingAction();
                }
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    // ---- 另存为（Ctrl+Shift+S）----
    if (saveAsPopup_) {
        ImGui::OpenPopup("Save Scene As");
        saveAsPopup_ = false;
    }
    if (ImGui::BeginPopupModal("Save Scene As", nullptr,
                               ImGuiWindowFlags_AlwaysAutoResize)) {
        char buffer[512];
        std::snprintf(buffer, sizeof(buffer), "%s", saveAsPathBuffer_.c_str());
        ImGui::SetNextItemWidth(420.0f);
        if (ImGui::InputText("Path", buffer, sizeof(buffer))) {
            saveAsPathBuffer_ = buffer;
        }
        if (ImGui::Button("Save")) {
            const std::string path = saveAsPathBuffer_;
            ImGui::CloseCurrentPopup();
            if (!path.empty()) SaveSceneAs(path);
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }

    // ---- 全局 F2 重命名 ----
    if (renamePopup_) {
        ImGui::OpenPopup("Rename Entity##global");
        renamePopup_ = false;
    }
    if (ImGui::BeginPopupModal("Rename Entity##global", nullptr,
                               ImGuiWindowFlags_AlwaysAutoResize)) {
        char buffer[256];
        std::snprintf(buffer, sizeof(buffer), "%s", renameBuffer_.c_str());
        ImGui::SetNextItemWidth(320.0f);
        if (ImGui::InputText("Name", buffer, sizeof(buffer)) ||
            ImGui::IsWindowAppearing()) {
            renameBuffer_ = buffer;
        }
        if (ImGui::Button("OK")) {
            auto entity = world_.FindByUUID(renameTarget_);
            if (entity.IsValid() && !renameBuffer_.empty()) {
                const std::string before = std::string(entity.GetName());
                entity.SetName(renameBuffer_);
                if (ctx_.commands != nullptr) {
                    commandStack_.PushExecuted(
                        ctx_, std::make_unique<stringra::editor::RenameEntityCommand>(
                                  renameTarget_, before, renameBuffer_));
                }
                ctx_.sceneDirty = true;
                ctx_.sceneVersion++;
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
}

int EditorApp::Run() {
    if (!Initialize()) {
        Shutdown();
        return 1;
    }

    stringra::FrameClock clock;
    stringra::editor::ViewportPanel* viewportPanel = nullptr;
    stringra::editor::StatsPanel*    statsPanel    = nullptr;
    for (auto& panel : panels_) {
        if (panel->GetName() == std::string_view("Viewport")) {
            viewportPanel = static_cast<stringra::editor::ViewportPanel*>(panel.get());
        } else if (panel->GetName() == std::string_view("Stats")) {
            statsPanel = static_cast<stringra::editor::StatsPanel*>(panel.get());
        }
    }

    double lastTitleUpdate = 0.0;

    while (!quitRequested_ && window_ != nullptr) {
        platform_->PumpEvents();
        ctx_.pendingDroppedFiles = platform_->TakeDroppedFiles();

        // 窗口关闭请求：脏场景先弹"保存/不保存/取消"（AC-24）。
        if (window_->WantsClose() &&
            pendingAction_ == PendingAction::None && !unsavedPopupRequested_) {
            RequestExit();
        }

        // PIE 状态同步（Inspector 只读、Gizmo 隐藏、视口渲染运行时世界）。
        ctx_.playActive  = pie_.IsActive();
        ctx_.playPaused  = pie_.IsPaused();
        ctx_.renderWorld = pie_.RuntimeWorld();

        clock.Tick();
        const stringra::FrameTimeStats& stats = clock.Stats();

        if (viewportPanel != nullptr) {
            viewportFocused_ = viewportPanel->IsHovered();
        }
        UpdateCameraInput(stats.deltaSeconds);

        if (statsPanel != nullptr) {
            statsPanel->fps = stats.smoothedFps;
            statsPanel->frameTimeMs = stats.frameTimeP95Ms;
            statsPanel->drawCalls = ctx_.renderDrawCalls;
            statsPanel->triangles = ctx_.renderTriangles;
        }
        lastFps_ = stats.smoothedFps;
        lastFrameP95Ms_ = stats.frameTimeP95Ms;

        // M7：推进 PIE 运行时（逻辑 → 物理 → 音频），同步统计与调试线。
#if defined(STRINGRA_NET_AVAILABLE)
        if (network_ != nullptr) network_->Tick(stats.deltaSeconds);
#endif
        pie_.Tick(stats.deltaSeconds);
        ctx_.runtimePhysicsBodies   = pie_.PhysicsBodyCount();
        ctx_.runtimeAudioVoices     = pie_.AudioActiveVoiceCount();
        ctx_.runtimeLogicInstances  = pie_.LogicInstanceCount();
        ctx_.physicsDebugLines.clear();
#if defined(STRINGRA_PHYSICS_AVAILABLE)
        if (pie_.IsActive() && ctx_.showPhysicsDebug) {
            const auto lines = pie_.DebugLines();
            for (std::size_t i = 0; i + 1 < lines.size(); i += 2) {
                ctx_.physicsDebugLines.push_back(
                    {lines[i].position, lines[i + 1].position, lines[i].color});
            }
        }
#endif

        // 1) 场景渲染到视口 RT（ImGui 帧之前）
        for (auto& panel : panels_) panel->OnRender(ctx_);

        // 2) ImGui 帧
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();
        ProcessShortcuts();

        DrawDockspace();
        for (auto& panel : panels_) {
            if (panel->GetName() == std::string_view("MenuBar")) {
                panel->OnDraw(ctx_);
            }
        }
        for (auto& panel : panels_) {
            if (panel->GetName() != std::string_view("MenuBar")) panel->OnDraw(ctx_);
        }

        // 打开项目弹窗
        if (openProjectPopup_) {
            ImGui::OpenPopup("Open Project");
            openProjectPathBuffer_ = hasProject_ ? project_.FilePath() : std::string();
            openProjectPopup_ = false;
        }
        if (ImGui::BeginPopupModal("Open Project", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
            char buffer[512];
            std::snprintf(buffer, sizeof(buffer), "%s", openProjectPathBuffer_.c_str());
            if (ImGui::InputText("Path", buffer, sizeof(buffer))) {
                openProjectPathBuffer_ = buffer;
            }
            if (ImGui::Button("Open")) {
                OpenProject(openProjectPathBuffer_);
                LoadDefaultScene();
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }

        DrawEditorModals();

        // 未被 Asset Browser 消费的拖放文件在帧尾丢弃，避免影响后续帧。
        ctx_.pendingDroppedFiles.clear();

        ImGui::Render();

        // 3) 提交到交换链
        device_->BeginFrame();
        device_->ClearBackbuffer(0.15f, 0.16f, 0.18f, 1.0f, 1.0f);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        device_->EndFrame();
        device_->Present();

        // 4) 帧尾：延迟销毁实体
        world_.ApplyPending();
        if (ctx_.renderWorld != nullptr) ctx_.renderWorld->ApplyPending();

        // 标题栏
        if (stats.totalSeconds - lastTitleUpdate >= 0.5) {
            lastTitleUpdate = stats.totalSeconds;
            const std::string scene = ctx_.scenePath.empty() ? "Untitled" : ctx_.scenePath;
            std::string playState;
            if (pie_.IsActive()) playState = pie_.IsPaused() ? " | PAUSED" : " | PLAY";
            window_->SetTitle(fmt::format("Stringra Editor | {} | {}{}{} | {:.0f} FPS",
                                          hasProject_ ? project_.Name() : "No Project",
                                          scene, ctx_.sceneDirty ? " *" : "",
                                          playState, stats.smoothedFps));
        }

        if (options_.maxFrames > 0 &&
            stats.frameIndex >= static_cast<std::uint64_t>(options_.maxFrames)) {
            STRINGRA_LOG_INFO("editor", "--frames limit reached ({})", options_.maxFrames);
            break;
        }
    }

    STRINGRA_LOG_INFO("editor", "editor shutting down after {} frames", clock.Stats().frameIndex);
    Shutdown();
    return 0;
}

} // namespace stringra::editor
