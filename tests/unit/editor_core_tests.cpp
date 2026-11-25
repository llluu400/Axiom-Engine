#include "ax/editor_core/BuiltinAssets.h"
#include "ax/editor_core/CommandStack.h"
#include "ax/editor_core/ConsoleLogSink.h"
#include "ax/editor_core/EditorCameraController.h"
#include "ax/editor_core/EditorCommands.h"
#include "ax/editor_core/EditorContext.h"
#include "ax/editor_core/Gizmo.h"
#include "ax/editor_core/Picking.h"
#include "ax/editor_core/PieController.h"
#include "ax/editor_core/Project.h"
#include "ax/editor_core/Selection.h"

#include "ax/core/Log.h"
#include "ax/core/Path.h"
#include "ax/assets/AssetDatabase.h"
#include "ax/scene/Serialization.h"
#include "ax/scene/World.h"
#include "ax/scene/components/AudioSourceComponent.h"
#include "ax/scene/components/CameraComponent.h"
#include "ax/scene/components/Hierarchy.h"
#include "ax/scene/components/LightComponents.h"
#include "ax/scene/components/LogicModuleComponent.h"
#include "ax/scene/components/MeshRendererComponent.h"
#include "ax/scene/components/PhysicsComponents.h"
#include "ax/scene/components/TransformComponent.h"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <set>
#include <thread>
#include <unordered_map>

namespace {

void SetEnv(const char* name, const char* value) {
#if defined(_WIN32)
    _putenv_s(name, value);
#else
    setenv(name, value, 1);
#endif
}

void UnsetEnv(const char* name) {
#if defined(_WIN32)
    _putenv_s(name, "");
#else
    unsetenv(name);
#endif
}

std::string MakeTempDir(std::string_view name) {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto dir = std::filesystem::temp_directory_path() /
                     ("axiom_m4_" + std::string(name) + "_" + std::to_string(stamp));
    std::filesystem::create_directories(dir);
    return dir.string();
}

} // namespace

// ===========================================================================
// Selection
// ===========================================================================

TEST_CASE("Selection: select replaces, add accumulates", "[editor]") {
    ax::editor::Selection selection;
    REQUIRE(selection.IsEmpty());

    selection.Select(0x11ull);
    REQUIRE(selection.Size() == 1);
    REQUIRE(selection.Primary() == 0x11ull);

    selection.Select(0x22ull);
    REQUIRE(selection.Size() == 1);
    REQUIRE(selection.Primary() == 0x22ull);
    REQUIRE_FALSE(selection.IsSelected(0x11ull));

    selection.Add(0x33ull);
    selection.Add(0x11ull);
    REQUIRE(selection.Size() == 3);
    REQUIRE(selection.Primary() == 0x11ull);

    selection.Remove(0x11ull);
    REQUIRE(selection.Size() == 2);
    REQUIRE(selection.Primary() == 0x33ull);

    selection.Clear();
    REQUIRE(selection.Primary() == ax::kInvalidEntityId);
}

TEST_CASE("Selection: toggle adds and removes", "[editor]") {
    ax::editor::Selection selection;
    selection.Toggle(0xAAull);
    REQUIRE(selection.IsSelected(0xAAull));
    selection.Toggle(0xAAull);
    REQUIRE_FALSE(selection.IsSelected(0xAAull));
}

// ===========================================================================
// Project
// ===========================================================================

TEST_CASE("Project: json round-trip", "[editor]") {
    const std::string root = MakeTempDir("project");
    const std::string filePath = ax::JoinPath(root, "demo.axproject.json");

    ax::editor::Project project;
    project.SetName("Demo");
    project.SetDefaultScene("scenes/main.axscene.json");

    auto saveResult = project.Save(filePath);
    REQUIRE(saveResult.ok());

    auto loadResult = ax::editor::Project::Load(filePath);
    REQUIRE(loadResult.ok());

    const auto& loaded = loadResult.value();
    REQUIRE(loaded.Name() == "Demo");
    REQUIRE(loaded.DefaultScene() == "scenes/main.axscene.json");
    REQUIRE(loaded.RootDirectory() == root);

    std::filesystem::remove_all(root);
}

TEST_CASE("Project: resolve rejects path escape", "[editor]") {
    const std::string root = MakeTempDir("resolve");
    const std::string filePath = ax::JoinPath(root, "demo.axproject.json");

    ax::editor::Project project;
    REQUIRE(project.Save(filePath).ok());
    auto loadResult = ax::editor::Project::Load(filePath);
    REQUIRE(loadResult.ok());

    const auto& loaded = loadResult.value();
    auto inside = loaded.Resolve("scenes/main.axscene.json");
    REQUIRE(inside.ok());
    REQUIRE(ax::NormalizePath(inside.value()).starts_with(root));

    auto escape = loaded.Resolve("../outside.json");
    REQUIRE_FALSE(escape.ok());

    std::filesystem::remove_all(root);
}

TEST_CASE("Project: recent projects accumulate and deduplicate", "[editor]") {
    const std::string configDir = MakeTempDir("config");
    const std::string oldConfig = ax::editor::paths::ConfigDirectory();

    SetEnv("AX_EDITOR_CONFIG_DIR", configDir.c_str());
    const auto pathA = ax::JoinPath(configDir, "a.axproject.json");
    const auto pathB = ax::JoinPath(configDir, "b.axproject.json");

    REQUIRE(ax::editor::PushRecentProject(pathA).ok());
    REQUIRE(ax::editor::PushRecentProject(pathB).ok());
    REQUIRE(ax::editor::PushRecentProject(pathA).ok());

    const auto recent = ax::editor::LoadRecentProjects();
    REQUIRE(recent.size() == 2);
    REQUIRE(recent.front() == ax::NormalizePath(pathA));

    UnsetEnv("AX_EDITOR_CONFIG_DIR");
    (void)oldConfig;
    std::filesystem::remove_all(configDir);
}

// ===========================================================================
// Paths
// ===========================================================================

TEST_CASE("Paths: AX_EDITOR_INI overrides layout ini path", "[editor]") {
    const std::string overridePath = MakeTempDir("ini") + "/custom_layout.ini";
    SetEnv("AX_EDITOR_INI", overridePath.c_str());
    REQUIRE(ax::editor::paths::LayoutIniPath() == overridePath);
    UnsetEnv("AX_EDITOR_INI");

    const auto fallback = ax::editor::paths::LayoutIniPath();
    REQUIRE_FALSE(fallback.empty());
    REQUIRE(fallback.find("editor_layout.ini") != std::string::npos);
}

// ===========================================================================
// ConsoleLogSink
// ===========================================================================

TEST_CASE("ConsoleLogSink: stores entries and filters by level", "[editor]") {
    ax::editor::ConsoleLogSink sink;

    ax::LogEntry info;
    info.level    = ax::LogLevel::Info;
    info.category = "test";
    info.message  = "hello";
    sink.Write(info);

    ax::LogEntry warn = info;
    warn.level   = ax::LogLevel::Warn;
    warn.message = "careful";
    sink.Write(warn);

    REQUIRE(sink.Snapshot().size() == 2);
    REQUIRE(sink.SnapshotFiltered().size() == 2);

    sink.SetLevelFilter(ax::LogLevel::Warn);
    const auto filtered = sink.SnapshotFiltered();
    REQUIRE(filtered.size() == 1);
    REQUIRE(filtered.front().message == "careful");
}

TEST_CASE("ConsoleLogSink: filters by category", "[editor]") {
    ax::editor::ConsoleLogSink sink;

    ax::LogEntry entry;
    entry.level = ax::LogLevel::Info;
    entry.category = "render";
    entry.message = "draw";
    sink.Write(entry);

    entry.category = "scene";
    sink.Write(entry);

    sink.SetCategoryFilter("render");
    const auto filtered = sink.SnapshotFiltered();
    REQUIRE(filtered.size() == 1);
    REQUIRE(filtered.front().category == "render");
}

TEST_CASE("ConsoleLogSink: ring buffer caps at kMaxEntries", "[editor]") {
    ax::editor::ConsoleLogSink sink;

    ax::LogEntry entry;
    entry.level = ax::LogLevel::Info;
    entry.category = "spam";
    for (std::size_t i = 0; i < ax::editor::ConsoleLogSink::kMaxEntries + 100; ++i) {
        entry.message = "line " + std::to_string(i);
        sink.Write(entry);
    }

    const auto snapshot = sink.Snapshot();
    REQUIRE(snapshot.size() == ax::editor::ConsoleLogSink::kMaxEntries);
    // 最早的 100 条已被丢弃
    REQUIRE(snapshot.front().message == "line 100");
}

TEST_CASE("ConsoleLogSink: concurrent writes stay consistent", "[editor]") {
    ax::editor::ConsoleLogSink sink;

    constexpr int kThreads = 4;
    constexpr int kPerThread = 250;
    std::vector<std::thread> workers;
    workers.reserve(kThreads);
    for (int t = 0; t < kThreads; ++t) {
        workers.emplace_back([&sink, t] {
            ax::LogEntry entry;
            entry.level = ax::LogLevel::Info;
            entry.category = "thread";
            for (int i = 0; i < kPerThread; ++i) {
                entry.message = std::to_string(t) + ":" + std::to_string(i);
                sink.Write(entry);
            }
        });
    }
    for (auto& worker : workers) worker.join();

    REQUIRE(sink.Snapshot().size() == static_cast<std::size_t>(kThreads * kPerThread));
    sink.Clear();
    REQUIRE(sink.Snapshot().empty());
}

// ===========================================================================
// EditorCameraController
// ===========================================================================

TEST_CASE("Camera: pitch clamps to +-89 degrees", "[editor]") {
    ax::editor::EditorCameraController camera;

    ax::editor::CameraInputState input;
    input.leftMouseDown = true;
    input.altDown = true;
    input.mouseDeltaY = -10000.0f;
    camera.OnInput(input, 0.016f);
    REQUIRE(camera.PitchDeg() <= ax::editor::EditorCameraController::kMaxPitchDeg);
    REQUIRE(camera.PitchDeg() >= ax::editor::EditorCameraController::kMinPitchDeg);

    input.mouseDeltaY = 10000.0f;
    camera.OnInput(input, 0.016f);
    REQUIRE(camera.PitchDeg() >= ax::editor::EditorCameraController::kMinPitchDeg);
    REQUIRE(camera.PitchDeg() <= ax::editor::EditorCameraController::kMaxPitchDeg);
}

TEST_CASE("Camera: forward matches yaw and pitch", "[editor]") {
    ax::editor::EditorCameraController camera;
    camera.SetAngles(0.0f, 0.0f);
    const glm::vec3 forward = camera.Forward();
    REQUIRE(std::abs(forward.x) < 1e-5f);
    REQUIRE(std::abs(forward.y) < 1e-5f);
    REQUIRE(std::abs(forward.z + 1.0f) < 1e-5f);

    camera.SetAngles(90.0f, 0.0f);
    const glm::vec3 yawed = camera.Forward();
    REQUIRE(std::abs(yawed.x + 1.0f) < 1e-5f);
    REQUIRE(std::abs(yawed.z) < 1e-5f);
}

TEST_CASE("Camera: W moves along forward direction", "[editor]") {
    ax::editor::EditorCameraController camera;
    camera.SetAngles(0.0f, 0.0f);
    camera.SetOrbitTarget(glm::vec3(0.0f));

    const glm::vec3 before = camera.Position();

    ax::editor::CameraInputState input;
    input.rightMouseDown = true;
    input.keyW = true;
    camera.OnInput(input, 0.1f);

    const glm::vec3 after = camera.Position();
    REQUIRE(after.z < before.z);          // 前进 = -Z
    REQUIRE(std::abs(after.x - before.x) < 1e-4f);
}

TEST_CASE("Camera: focus sets distance from bounds radius", "[editor]") {
    ax::editor::EditorCameraController camera;

    ax::editor::Aabb bounds;
    bounds.min = glm::vec3(-4.0f, 0.0f, -4.0f);
    bounds.max = glm::vec3(4.0f, 2.0f, 4.0f);
    camera.FocusOn(bounds);

    REQUIRE(camera.FocusTarget() == glm::vec3(0.0f, 1.0f, 0.0f));
    REQUIRE(camera.Distance() >= ax::editor::EditorCameraController::kMinDistance);
    REQUIRE(camera.Distance() <= ax::editor::EditorCameraController::kMaxDistance);
}

TEST_CASE("Camera: scroll zoom changes distance within limits", "[editor]") {
    ax::editor::EditorCameraController camera;
    camera.SetDistance(10.0f);

    ax::editor::CameraInputState input;
    input.scrollDelta = 3.0f;   // 向上滚 → 拉近
    camera.OnInput(input, 0.016f);
    REQUIRE(camera.Distance() < 10.0f);

    input.scrollDelta = -30.0f; // 向下滚 → 拉远但受限
    camera.OnInput(input, 0.016f);
    REQUIRE(camera.Distance() <= ax::editor::EditorCameraController::kMaxDistance);
}

// ===========================================================================
// BuiltinAssets
// ===========================================================================

TEST_CASE("BuiltinAssets: catalog ids are unique and meshes non-empty", "[editor]") {
    const auto& catalog = ax::editor::BuiltinMeshCatalog();
    REQUIRE(catalog.size() == 4);

    std::set<ax::EntityId> ids;
    for (const auto& info : catalog) {
        ids.insert(info.id);
        REQUIRE(info.id != ax::kInvalidEntityId);
        REQUIRE_FALSE(info.name.empty());

        const auto mesh = ax::editor::BuildBuiltinMesh(info.id);
        REQUIRE_FALSE(mesh.vertices.empty());
        REQUIRE_FALSE(mesh.indices.empty());
    }
    REQUIRE(ids.size() == catalog.size());
}

TEST_CASE("BuiltinAssets: lookup by name and id agree", "[editor]") {
    const auto* cube = ax::editor::FindBuiltinMesh("Cube");
    REQUIRE(cube != nullptr);
    REQUIRE(ax::editor::FindBuiltinMeshById(cube->id) == cube);
    REQUIRE(ax::editor::FindBuiltinMesh("Unknown") == nullptr);
    REQUIRE(ax::editor::FindBuiltinMeshById(ax::kInvalidEntityId) == nullptr);
}

// ===========================================================================
// Picking（M5-1）
// ===========================================================================

namespace {

struct PickFixture {
    ax::scene::World                                   world;
    std::unordered_map<ax::EntityId, ax::render::Mesh> meshes;
    ax::editor::PickMeshLookup                         lookup;

    PickFixture() {
        const auto* cube = ax::editor::FindBuiltinMesh("Cube");
        REQUIRE(cube != nullptr);
        meshes[cube->id] = ax::editor::BuildBuiltinMesh(cube->id);
        lookup = [this](ax::EntityId id) -> const ax::render::Mesh* {
            auto it = meshes.find(id);
            return it == meshes.end() ? nullptr : &it->second;
        };
    }

    ax::scene::Entity AddCube(const glm::vec3& position) {
        const auto* cube = ax::editor::FindBuiltinMesh("Cube");
        auto entity = world.CreateEntity("Cube");
        auto& transform = entity.Add<ax::scene::TransformComponent>();
        transform.position = position;
        auto& renderer = entity.Add<ax::scene::MeshRendererComponent>();
        renderer.meshUuid     = cube->id;
        renderer.materialUuid = cube->id;
        return entity;
    }
};

} // namespace

TEST_CASE("Picking: center screen ray points forward", "[editor][picking]") {
    ax::render::Camera camera;
    camera.position = glm::vec3(0.0f, 0.0f, 5.0f);
    camera.pitchDeg = 0.0f;
    camera.yawDeg   = 0.0f;

    const auto ray = ax::editor::MakePickRay(camera, 16.0f / 9.0f, 800.0f, 450.0f, 1600.0f, 900.0f);
    REQUIRE(glm::length(ray.direction - glm::vec3(0.0f, 0.0f, -1.0f)) < 1e-4f);
    REQUIRE(glm::length(ray.origin - camera.position) < 1e-4f);
}

TEST_CASE("Picking: ray hits nearest cube", "[editor][picking]") {
    PickFixture fixture;
    auto near = fixture.AddCube(glm::vec3(0.0f, 0.0f, 0.0f));
    auto far  = fixture.AddCube(glm::vec3(0.0f, 0.0f, -3.0f));

    const ax::editor::PickRay ray{glm::vec3(0.0f, 0.0f, 5.0f), glm::vec3(0.0f, 0.0f, -1.0f)};
    const auto hit = ax::editor::PickEntity(fixture.world, ray, fixture.lookup);
    REQUIRE(hit.has_value());
    REQUIRE(hit->entity == near.uuid);
    REQUIRE(std::abs(hit->distance - 4.5f) < 1e-3f);

    fixture.world.DestroyEntity(far);
    fixture.world.ApplyPending();
}

TEST_CASE("Picking: ray miss returns nullopt", "[editor][picking]") {
    PickFixture fixture;
    fixture.AddCube(glm::vec3(0.0f, 0.0f, 0.0f));

    const ax::editor::PickRay ray{glm::vec3(3.0f, 0.0f, 5.0f), glm::vec3(0.0f, 0.0f, -1.0f)};
    REQUIRE_FALSE(ax::editor::PickEntity(fixture.world, ray, fixture.lookup).has_value());
}

TEST_CASE("Picking: non-mesh entities are skipped", "[editor][picking]") {
    ax::scene::World world;
    auto empty = world.CreateEntity("Empty");
    empty.Add<ax::scene::TransformComponent>();

    const ax::editor::PickRay ray{glm::vec3(0.0f, 0.0f, 5.0f), glm::vec3(0.0f, 0.0f, -1.0f)};
    REQUIRE_FALSE(ax::editor::PickEntity(world, ray, nullptr, 0.0f).has_value());
}

TEST_CASE("Picking: screen rect selects visible cubes", "[editor][picking]") {
    PickFixture fixture;
    fixture.AddCube(glm::vec3(-1.0f, 0.0f, 0.0f));
    fixture.AddCube(glm::vec3(1.0f, 0.0f, 0.0f));

    ax::render::Camera camera;
    camera.position = glm::vec3(0.0f, 0.0f, 5.0f);
    camera.pitchDeg = 0.0f;
    camera.yawDeg   = 0.0f;

    const auto all = ax::editor::PickEntitiesInScreenRect(
        fixture.world, camera, 1.0f, 0.0f, 0.0f, 400.0f, 400.0f, 400.0f, 400.0f,
        fixture.lookup);
    REQUIRE(all.size() == 2);

    const auto none = ax::editor::PickEntitiesInScreenRect(
        fixture.world, camera, 1.0f, 0.0f, 380.0f, 40.0f, 400.0f, 400.0f, 400.0f,
        fixture.lookup);
    REQUIRE(none.empty());
}

// ===========================================================================
// 层级换父（M5-2）
// ===========================================================================

TEST_CASE("Hierarchy: reparent keeps world transform", "[editor][hierarchy]") {
    ax::scene::World world;

    auto oldParent = world.CreateEntity("OldParent");
    auto& oldTransform = oldParent.Add<ax::scene::TransformComponent>();
    oldTransform.position = glm::vec3(1.0f, 2.0f, 3.0f);
    oldTransform.rotation = glm::quat(glm::radians(glm::vec3(0.0f, 45.0f, 0.0f)));

    auto child = world.CreateEntity("Child");
    auto& childTransform = child.Add<ax::scene::TransformComponent>();
    childTransform.position = glm::vec3(0.5f, -1.0f, 2.0f);
    childTransform.scale    = glm::vec3(2.0f, 3.0f, 0.5f);
    world.SetParent(child, oldParent);

    auto newParent = world.CreateEntity("NewParent");
    auto& newTransform = newParent.Add<ax::scene::TransformComponent>();
    newTransform.position = glm::vec3(-4.0f, 1.0f, 0.5f);
    newTransform.rotation = glm::quat(glm::radians(glm::vec3(10.0f, -20.0f, 30.0f)));

    const glm::mat4 before         = ax::editor::ComputeEntityWorldMatrix(world, child);
    const glm::mat4 newParentWorld = ax::editor::ComputeEntityWorldMatrix(world, newParent);
    const glm::mat4 local          = ax::editor::ComputeLocalMatrixUnderParent(before, newParentWorld);

    world.SetParent(child, newParent);

    glm::vec3 position(0.0f);
    glm::quat rotation(1.0f, 0.0f, 0.0f, 0.0f);
    glm::vec3 scale(1.0f);
    REQUIRE(ax::editor::DecomposeTRS(local, position, rotation, scale));
    auto* transform = child.Get<ax::scene::TransformComponent>();
    REQUIRE(transform != nullptr);
    transform->position = position;
    transform->rotation = rotation;
    transform->scale    = scale;

    const glm::mat4 after = ax::editor::ComputeEntityWorldMatrix(world, child);
    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 4; ++row) {
            REQUIRE(std::abs(after[column][row] - before[column][row]) < 1e-4f);
        }
    }
}

TEST_CASE("Hierarchy: unparent keeps world transform", "[editor][hierarchy]") {
    ax::scene::World world;

    auto parent = world.CreateEntity("Parent");
    auto& parentTransform = parent.Add<ax::scene::TransformComponent>();
    parentTransform.position = glm::vec3(2.0f, 10.0f, -1.0f);
    parentTransform.rotation = glm::quat(glm::radians(glm::vec3(0.0f, 90.0f, 0.0f)));

    auto child = world.CreateEntity("Child");
    child.Add<ax::scene::TransformComponent>();
    world.SetParent(child, parent);

    const glm::mat4 before = ax::editor::ComputeEntityWorldMatrix(world, child);
    const glm::mat4 local  = ax::editor::ComputeLocalMatrixUnderParent(before, glm::mat4(1.0f));

    world.DetachFromParent(child);

    glm::vec3 position(0.0f);
    glm::quat rotation(1.0f, 0.0f, 0.0f, 0.0f);
    glm::vec3 scale(1.0f);
    REQUIRE(ax::editor::DecomposeTRS(local, position, rotation, scale));
    auto* transform = child.Get<ax::scene::TransformComponent>();
    REQUIRE(transform != nullptr);
    transform->position = position;
    transform->rotation = rotation;
    transform->scale    = scale;

    const glm::mat4 after = ax::editor::ComputeEntityWorldMatrix(world, child);
    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 4; ++row) {
            REQUIRE(std::abs(after[column][row] - before[column][row]) < 1e-4f);
        }
    }
}

TEST_CASE("Hierarchy: singular local matrix is rejected", "[editor][hierarchy]") {
    const glm::mat4 zeroScale = glm::scale(glm::mat4(1.0f), glm::vec3(0.0f, 1.0f, 1.0f));

    glm::vec3 position(0.0f);
    glm::quat rotation(1.0f, 0.0f, 0.0f, 0.0f);
    glm::vec3 scale(1.0f);
    REQUIRE_FALSE(ax::editor::DecomposeTRS(zeroScale, position, rotation, scale));
}

// ===========================================================================
// 示例项目（M4 手工验收依赖这份场景）
// ===========================================================================

TEST_CASE("Sample project and scene load", "[editor][sample]") {
    const std::string projectPath =
        ax::JoinPath(AX_SOURCE_DIR, "samples/minimal/minimal.axproject.json");

    auto projectResult = ax::editor::Project::Load(projectPath);
    REQUIRE(projectResult.ok());
    const auto& project = projectResult.value();
    REQUIRE(project.Name() == "Axiom Minimal");
    REQUIRE(project.DefaultScene() == "scenes/main.axscene.json");

    auto scenePathResult = project.Resolve(project.DefaultScene());
    REQUIRE(scenePathResult.ok());

    ax::scene::World world;
    REQUIRE(ax::scene::LoadScene(world, scenePathResult.value()).ok());
    REQUIRE(world.EntityCount() == 7);

    REQUIRE(world.Registry().view<ax::scene::DirectionalLightComponent>().size() == 1);
    REQUIRE(world.Registry().view<ax::scene::PointLightComponent>().size() == 1);
    REQUIRE(world.Registry().view<ax::scene::MeshRendererComponent>().size() == 4);

    // M7：示例场景同时覆盖物理、音频监听与逻辑模块。
    REQUIRE(world.Registry().view<ax::scene::RigidBodyComponent>().size() == 3);
    REQUIRE(world.Registry().view<ax::scene::ColliderComponent>().size() == 3);
    REQUIRE(world.Registry().view<ax::scene::AudioListenerComponent>().size() == 1);
    REQUIRE(world.Registry().view<ax::scene::LogicModuleComponent>().size() == 1);

    // 内置网格 UUID 必须能在目录中找到，否则渲染会回退
    for (auto handle : world.Registry().view<ax::scene::MeshRendererComponent>()) {
        const auto* mr = world.Registry().try_get<ax::scene::MeshRendererComponent>(handle);
        REQUIRE(mr != nullptr);
        REQUIRE(ax::editor::FindBuiltinMeshById(mr->meshUuid) != nullptr);
    }
}

// ===========================================================================
// M8 示例项目 hello_scene（AC-21）
// ===========================================================================

TEST_CASE("Hello scene loads with physics, audio and logic", "[editor][sample][m8]") {
    const std::string projectPath =
        ax::JoinPath(AX_SOURCE_DIR, "samples/hello_scene/hello_scene.axproj");

    auto projectResult = ax::editor::Project::Load(projectPath);
    REQUIRE(projectResult.ok());
    const auto& project = projectResult.value();
    REQUIRE(project.Name() == "Axiom Hello Scene");

    auto scenePathResult = project.Resolve(project.DefaultScene());
    REQUIRE(scenePathResult.ok());

    ax::scene::World world;
    REQUIRE(ax::scene::LoadScene(world, scenePathResult.value()).ok());
    REQUIRE(world.EntityCount() == 13);

    REQUIRE(world.Registry().view<ax::scene::DirectionalLightComponent>().size() == 1);
    REQUIRE(world.Registry().view<ax::scene::PointLightComponent>().size() == 1);
    REQUIRE(world.Registry().view<ax::scene::CameraComponent>().size() == 1);
    REQUIRE(world.Registry().view<ax::scene::RigidBodyComponent>().size() == 8);
    REQUIRE(world.Registry().view<ax::scene::ColliderComponent>().size() == 8);
    REQUIRE(world.Registry().view<ax::scene::AudioSourceComponent>().size() == 1);
    REQUIRE(world.Registry().view<ax::scene::AudioListenerComponent>().size() == 1);
    REQUIRE(world.Registry().view<ax::scene::LogicModuleComponent>().size() == 1);

    // 贴图材质与音频资产必须在 .meta 中声明为项目资产。
    ax::AssetDatabase assets;
    assets.SetProjectRoot(project.RootDirectory());
    REQUIRE(assets.Rescan().ok());
    REQUIRE(assets.FindByPath("assets/textures/checker.png").has_value());
    REQUIRE(assets.FindByPath("assets/materials/checker.axmat").has_value());
    REQUIRE(assets.FindByPath("assets/audio/tone.wav").has_value());
    REQUIRE(assets.Find(0xc100000000000002ull) != nullptr);
}

// ===========================================================================
// M8 性能基线 fixture（AC-25 / AC-30）
// ===========================================================================

TEST_CASE("Perf fixture loads 500 entities with ~1M triangles", "[editor][perf][m8]") {
    const std::string projectPath =
        ax::JoinPath(AX_SOURCE_DIR, "tests/fixtures/perf.axproj");
    auto projectResult = ax::editor::Project::Load(projectPath);
    REQUIRE(projectResult.ok());

    auto scenePath = projectResult.value().Resolve("scenes/perf_500.axscene.json");
    REQUIRE(scenePath.ok());

    ax::scene::World world;
    REQUIRE(ax::scene::LoadScene(world, scenePath.value()).ok());
    REQUIRE(world.EntityCount() == 506);
    REQUIRE(world.Registry().view<ax::scene::MeshRendererComponent>().size() == 500);
    REQUIRE(world.Registry().view<ax::scene::DirectionalLightComponent>().size() == 1);
    REQUIRE(world.Registry().view<ax::scene::PointLightComponent>().size() == 4);
}

// ===========================================================================
// M6-1 命令栈（AC-12）
// ===========================================================================

namespace {

struct CommandFixture {
    ax::scene::World                world;
    ax::editor::Selection           selection;
    ax::editor::CommandStack        commands;
    ax::editor::EditorContext       ctx;

    CommandFixture() {
        ctx.editorWorld = &world;
        ctx.selection   = &selection;
        ctx.commands    = &commands;
    }
};

class CountingCommand final : public ax::editor::ICommand {
public:
    CountingCommand(int& value, int delta, std::string name = "Count")
        : value_(value), delta_(delta), name_(std::move(name)) {}

    std::string_view GetName() const override { return name_; }
    void Execute(ax::editor::EditorContext&) override { value_ += delta_; }
    void Undo(ax::editor::EditorContext&) override { value_ -= delta_; }

private:
    int&        value_;
    int         delta_ = 0;
    std::string name_;
};

} // namespace

TEST_CASE("CommandStack: execute/undo/redo and names", "[editor][command]") {
    CommandFixture f;
    int value = 0;

    f.commands.Execute(f.ctx, std::make_unique<CountingCommand>(value, 5, "Add 5"));
    REQUIRE(value == 5);
    REQUIRE(f.commands.Count() == 1);
    REQUIRE(f.commands.CanUndo());
    REQUIRE(f.commands.GetUndoName() == "Add 5");

    REQUIRE(f.commands.Undo(f.ctx));
    REQUIRE(value == 0);
    REQUIRE(f.commands.CanRedo());
    REQUIRE(f.commands.GetRedoName() == "Add 5");
    REQUIRE(f.commands.Count() == 0);

    REQUIRE(f.commands.Redo(f.ctx));
    REQUIRE(value == 5);
    REQUIRE(f.commands.Count() == 1);

    f.commands.Execute(f.ctx, std::make_unique<CountingCommand>(value, 1, "Add 1"));
    REQUIRE_FALSE(f.commands.CanRedo());
}

TEST_CASE("CommandStack: newest 200 commands retained", "[editor][command]") {
    CommandFixture f;
    int value = 0;

    for (int i = 0; i < 205; ++i) {
        f.commands.Execute(f.ctx, std::make_unique<CountingCommand>(value, 1));
    }
    REQUIRE(value == 205);
    REQUIRE(f.commands.Count() == ax::editor::CommandStack::kMaxDepth);
    REQUIRE(f.commands.Count() == 200);

    int undone = 0;
    while (f.commands.CanUndo()) {
        REQUIRE(f.commands.Undo(f.ctx));
        ++undone;
    }
    REQUIRE(undone == 200);
    // 最旧的 5 条已被丢弃，无法撤销。
    REQUIRE(value == 5);
}

TEST_CASE("CommandStack: transaction is one undo entry", "[editor][command]") {
    CommandFixture f;
    int value = 0;

    f.commands.BeginTransaction(f.ctx, "Drag Transform");
    REQUIRE(f.commands.IsInTransaction());
    f.commands.Execute(f.ctx, std::make_unique<CountingCommand>(value, 2));
    f.commands.Execute(f.ctx, std::make_unique<CountingCommand>(value, 3));
    REQUIRE(value == 5);
    REQUIRE(f.commands.Count() == 0);

    f.commands.EndTransaction(f.ctx);
    REQUIRE_FALSE(f.commands.IsInTransaction());
    REQUIRE(f.commands.Count() == 1);
    REQUIRE(f.commands.GetUndoName() == "Drag Transform");

    REQUIRE(f.commands.Undo(f.ctx));
    REQUIRE(value == 0);

    REQUIRE(f.commands.Redo(f.ctx));
    REQUIRE(value == 5);
}

TEST_CASE("CommandStack: cancel transaction reverts children", "[editor][command]") {
    CommandFixture f;
    int value = 0;

    f.commands.BeginTransaction(f.ctx, "Drag");
    f.commands.Execute(f.ctx, std::make_unique<CountingCommand>(value, 2));
    f.commands.Execute(f.ctx, std::make_unique<CountingCommand>(value, 3));
    REQUIRE(value == 5);

    f.commands.CancelTransaction(f.ctx);
    REQUIRE(value == 0);
    REQUIRE(f.commands.Count() == 0);
    REQUIRE_FALSE(f.commands.CanUndo());
}

TEST_CASE("CommandStack: transform edits merge into one undo", "[editor][command]") {
    CommandFixture f;
    auto entity = f.world.CreateEntity("Merged");
    entity.Add<ax::scene::TransformComponent>();

    const auto origin = ax::editor::CaptureTransform(f.world, entity.uuid);

    auto afterFirst = origin;
    afterFirst.position = glm::vec3(1.0f, 0.0f, 0.0f);
    afterFirst.Apply(f.world, entity.uuid);
    f.commands.PushExecuted(
        f.ctx, std::make_unique<ax::editor::TransformCommand>(
                   entity.uuid, origin, afterFirst, "Move Entity"));

    auto afterSecond = afterFirst;
    afterSecond.position = glm::vec3(2.0f, 0.0f, 0.0f);
    afterSecond.Apply(f.world, entity.uuid);
    f.commands.PushExecuted(
        f.ctx, std::make_unique<ax::editor::TransformCommand>(
                   entity.uuid, afterFirst, afterSecond, "Move Entity"));

    REQUIRE(f.commands.Count() == 1);
    REQUIRE(f.commands.GetUndoName() == "Move Entity");

    REQUIRE(f.commands.Undo(f.ctx));
    const auto restored = ax::editor::CaptureTransform(f.world, entity.uuid);
    REQUIRE(restored.position.x == Catch::Approx(0.0f));

    REQUIRE(f.commands.Redo(f.ctx));
    const auto redone = ax::editor::CaptureTransform(f.world, entity.uuid);
    REQUIRE(redone.position.x == Catch::Approx(2.0f));
}

TEST_CASE("CommandStack: AC-12 edit sequence undo/redo", "[editor][command]") {
    CommandFixture f;

    auto parent = f.world.CreateEntity("Parent");
    parent.Add<ax::scene::TransformComponent>();
    parent.Add<ax::scene::MeshRendererComponent>();
    const std::size_t initialCount = f.world.EntityCount();

    ax::render::Material material;
    material.albedo = glm::vec3(0.8f, 0.8f, 0.8f);
    f.ctx.materialLookup = [&material](ax::AssetId) -> ax::render::Material* {
        return &material;
    };

    // 1) 创建实体
    ax::editor::CreateEntityDesc desc;
    desc.name   = "Cube";
    desc.meshId = 0x1234;
    auto createCommand = std::make_unique<ax::editor::CreateEntityCommand>(desc);
    const ax::EntityId createdId = createCommand->CreatedEntity();
    f.commands.Execute(f.ctx, std::move(createCommand));
    REQUIRE(f.world.FindByUUID(createdId).IsValid());
    REQUIRE(f.commands.GetUndoName() == "Create Cube");

    // 2) 改 Transform（模拟直接编辑后入栈）
    const auto beforeTransform = ax::editor::CaptureTransform(f.world, createdId);
    auto afterTransform = beforeTransform;
    afterTransform.position = glm::vec3(1.0f, 2.0f, 3.0f);
    afterTransform.Apply(f.world, createdId);
    f.commands.PushExecuted(
        f.ctx, std::make_unique<ax::editor::TransformCommand>(
                   createdId, beforeTransform, afterTransform, "Move Entity"));
    REQUIRE(f.commands.GetUndoName() == "Move Entity");

    // 3) 改材质颜色
    const glm::vec3 colorBefore = material.albedo;
    const glm::vec3 colorAfter(1.0f, 0.2f, 0.1f);
    material.albedo = colorAfter;
    f.commands.PushExecuted(
        f.ctx, std::make_unique<ax::editor::MaterialAlbedoCommand>(
                   desc.meshId, colorBefore, colorAfter));
    REQUIRE(f.commands.GetUndoName() == "Change Material Color");

    // 4) 重命名
    auto created = f.world.FindByUUID(createdId);
    const std::string nameBefore = created.GetName();
    created.SetName("Renamed");
    f.commands.PushExecuted(
        f.ctx, std::make_unique<ax::editor::RenameEntityCommand>(
                   createdId, nameBefore, "Renamed"));
    REQUIRE(f.commands.GetUndoName() == "Rename Entity");

    // 5) 改父子
    const auto beforeReparent = ax::editor::CaptureTransform(f.world, createdId);
    f.world.SetParent(f.world.FindByUUID(createdId), parent);
    const auto afterReparent = ax::editor::CaptureTransform(f.world, createdId);
    f.commands.PushExecuted(
        f.ctx, std::make_unique<ax::editor::ReparentEntityCommand>(
                   createdId, ax::kInvalidEntityId, parent.uuid,
                   beforeReparent, afterReparent));
    REQUIRE(f.commands.GetUndoName() == "Reparent Entity");
    REQUIRE(f.world.GetParent(f.world.FindByUUID(createdId)).uuid == parent.uuid);

    // 6) 删除实体
    nlohmann::json snapshot;
    REQUIRE(ax::scene::EntitiesToJSON(f.world, {createdId}, snapshot).ok());
    f.commands.Execute(
        f.ctx, std::make_unique<ax::editor::DeleteEntitiesCommand>(
                   snapshot, std::vector<ax::EntityId>{createdId},
                   std::vector<ax::EntityId>{createdId}));
    REQUIRE(f.commands.GetUndoName() == "Delete Entity");
    REQUIRE_FALSE(f.world.FindByUUID(createdId).IsValid());
    REQUIRE(f.commands.Count() == 6);

    // 连续撤销到底
    REQUIRE(f.commands.Undo(f.ctx));   // 撤销删除
    REQUIRE(f.world.FindByUUID(createdId).IsValid());
    REQUIRE(f.world.FindByUUID(createdId).GetName() == "Renamed");
    REQUIRE(f.world.GetParent(f.world.FindByUUID(createdId)).uuid == parent.uuid);

    REQUIRE(f.commands.Undo(f.ctx));   // 撤销换父
    REQUIRE_FALSE(f.world.GetParent(f.world.FindByUUID(createdId)).IsValid());

    REQUIRE(f.commands.Undo(f.ctx));   // 撤销重命名
    REQUIRE(f.world.FindByUUID(createdId).GetName() == "Cube");

    REQUIRE(f.commands.Undo(f.ctx));   // 撤销材质
    REQUIRE(material.albedo.x == Catch::Approx(colorBefore.x));

    REQUIRE(f.commands.Undo(f.ctx));   // 撤销变换
    REQUIRE(ax::editor::CaptureTransform(f.world, createdId).position.x ==
            Catch::Approx(0.0f));

    REQUIRE(f.commands.Undo(f.ctx));   // 撤销创建
    REQUIRE_FALSE(f.world.FindByUUID(createdId).IsValid());
    REQUIRE_FALSE(f.commands.CanUndo());
    REQUIRE(f.world.EntityCount() == initialCount);

    // 连续重做到底
    int redone = 0;
    while (f.commands.CanRedo()) {
        REQUIRE(f.commands.Redo(f.ctx));
        ++redone;
    }
    REQUIRE(redone == 6);
    REQUIRE(f.world.EntityCount() == initialCount);
    REQUIRE(material.albedo.x == Catch::Approx(colorAfter.x));
}

TEST_CASE("Serialization: subtree snapshot append and parent restore", "[editor][command]") {
    ax::scene::World world;
    auto outer = world.CreateEntity("Outer");
    outer.Add<ax::scene::TransformComponent>();
    auto group = world.CreateEntity("Group");
    group.Add<ax::scene::TransformComponent>();
    auto child = world.CreateEntity("Child");
    child.Add<ax::scene::TransformComponent>();
    world.SetParent(group, outer);
    world.SetParent(child, group);
    const auto childId = child.uuid;
    const std::size_t initialCount = world.EntityCount();

    nlohmann::json snapshot;
    REQUIRE(ax::scene::EntitiesToJSON(world, {group.uuid}, snapshot).ok());
    REQUIRE(snapshot["entities"].size() == 2);

    world.DestroyEntity(group);
    world.ApplyPending();
    REQUIRE(world.EntityCount() == initialCount - 2);

    std::vector<ax::EntityId> roots;
    REQUIRE(ax::scene::EntitiesFromJSON(snapshot, world, &roots).ok());
    REQUIRE(roots.size() == 1);
    REQUIRE(world.EntityCount() == initialCount);
    REQUIRE(world.FindByUUID(childId).IsValid());
    REQUIRE(world.GetParent(world.FindByUUID(group.uuid)).uuid == outer.uuid);
    REQUIRE(world.GetParent(world.FindByUUID(childId)).uuid == group.uuid);

    // 同一快照重复追加应明确失败，而不是产生重复 UUID 实体。
    auto duplicate = ax::scene::EntitiesFromJSON(snapshot, world, nullptr);
    REQUIRE_FALSE(duplicate.ok());
    REQUIRE(duplicate.error().code == ax::ErrorCode::AlreadyExists);
}

// ===========================================================================
// M6-4 Gizmo 数学（AC-11）
// ===========================================================================

TEST_CASE("Gizmo: projection and axis picking", "[editor][gizmo]") {
    ax::render::Camera camera;
    camera.position = glm::vec3(0.0f, 0.0f, 5.0f);

    const auto center = ax::editor::ProjectToScreen(
        camera, 1.0f, glm::vec3(0.0f, 0.0f, 0.0f), 800.0f, 600.0f);
    REQUIRE(center.has_value());
    REQUIRE(center->x == Catch::Approx(400.0f).margin(0.5f));
    REQUIRE(center->y == Catch::Approx(300.0f).margin(0.5f));

    ax::editor::GizmoLayout layout;
    layout.origin = glm::vec3(0.0f);
    const auto screens = ax::editor::BuildAxisScreens(
        camera, 1.0f, layout, 800.0f, 600.0f, 90.0f);
    REQUIRE(screens.size() == 3);

    for (const auto& screen : screens) {
        if (screen.axis == ax::editor::GizmoAxis::Z) continue;  // 朝向相机，退化
        const glm::vec2 mouse = (screen.start + screen.end) * 0.5f;
        const auto picked = ax::editor::PickGizmoAxis(
            camera, 1.0f, layout, 800.0f, 600.0f, mouse, 8.0f);
        REQUIRE(picked == screen.axis);
    }

    const auto miss = ax::editor::PickGizmoAxis(
        camera, 1.0f, layout, 800.0f, 600.0f, glm::vec2(5.0f, 5.0f), 8.0f);
    REQUIRE(miss == ax::editor::GizmoAxis::None);
}

TEST_CASE("Gizmo: snap steps are 0.25m / 15deg / 0.1", "[editor][gizmo]") {
    REQUIRE(ax::editor::SnapScalar(0.26f, ax::editor::kGizmoTranslateSnap) ==
            Catch::Approx(0.25f));
    REQUIRE(ax::editor::SnapScalar(-0.26f, ax::editor::kGizmoTranslateSnap) ==
            Catch::Approx(-0.25f));
    REQUIRE(ax::editor::SnapScalar(16.0f, ax::editor::kGizmoRotateSnapDeg) ==
            Catch::Approx(15.0f));
    REQUIRE(ax::editor::SnapScalar(0.14f, ax::editor::kGizmoScaleSnap) ==
            Catch::Approx(0.1f));
}

TEST_CASE("Gizmo: ray-plane drag along axis", "[editor][gizmo]") {
    ax::editor::PickRay ray;
    ray.origin    = glm::vec3(10.0f, 0.0f, 5.0f);
    ray.direction = glm::vec3(0.0f, 0.0f, -1.0f);

    const auto hit = ax::editor::IntersectRayPlane(
        ray, glm::vec3(0.0f), glm::vec3(0.0f, 0.0f, 1.0f));
    REQUIRE(hit.has_value());
    REQUIRE(hit->x == Catch::Approx(10.0f));
    REQUIRE(hit->z == Catch::Approx(0.0f));

    const auto drag = ax::editor::ComputeTranslateDelta(
        ray, glm::vec3(0.0f), glm::vec3(1.0f, 0.0f, 0.0f),
        glm::vec3(0.0f, 0.0f, -1.0f));
    REQUIRE(drag.alongAxis == Catch::Approx(10.0f));
    REQUIRE(drag.deltaWorld.x == Catch::Approx(10.0f));
    REQUIRE(drag.deltaWorld.y == Catch::Approx(0.0f));
}

TEST_CASE("Gizmo: local space axes follow entity rotation", "[editor][gizmo]") {
    const glm::mat4 world =
        glm::translate(glm::mat4(1.0f), glm::vec3(1.0f, 2.0f, 3.0f)) *
        glm::rotate(glm::mat4(1.0f), glm::radians(90.0f), glm::vec3(0.0f, 1.0f, 0.0f));

    const auto local = ax::editor::BuildGizmoLayout(world, ax::editor::GizmoSpace::Local);
    REQUIRE(local.origin.x == Catch::Approx(1.0f));
    REQUIRE(local.origin.y == Catch::Approx(2.0f));
    REQUIRE(glm::length(local.axis[0] - glm::vec3(0.0f, 0.0f, -1.0f)) ==
            Catch::Approx(0.0f).margin(1e-4f));
    REQUIRE(glm::length(local.axis[1] - glm::vec3(0.0f, 1.0f, 0.0f)) ==
            Catch::Approx(0.0f).margin(1e-4f));

    const auto global = ax::editor::BuildGizmoLayout(world, ax::editor::GizmoSpace::World);
    REQUIRE(glm::length(global.axis[0] - glm::vec3(1.0f, 0.0f, 0.0f)) ==
            Catch::Approx(0.0f).margin(1e-4f));
}

TEST_CASE("Gizmo: rotate and scale screen math", "[editor][gizmo]") {
    REQUIRE(ax::editor::ComputeScreenAngleDelta(
                glm::vec2(0.0f), glm::vec2(1.0f, 0.0f), glm::vec2(0.0f, 1.0f)) ==
            Catch::Approx(90.0f));

    REQUIRE(ax::editor::ComputeScaleFactor(
                glm::vec2(0.0f), glm::vec2(100.0f, 0.0f),
                glm::vec2(0.0f), glm::vec2(100.0f, 0.0f)) ==
            Catch::Approx(2.0f));
    REQUIRE(ax::editor::DistancePointSegment2D(
                glm::vec2(0.0f, 5.0f), glm::vec2(-10.0f, 0.0f), glm::vec2(10.0f, 0.0f)) ==
            Catch::Approx(5.0f));
}

// ===========================================================================
// M6-5 PIE 状态机（AC-16）
// ===========================================================================

TEST_CASE("PIE: snapshot isolation across play/pause/stop", "[editor][pie]") {
    ax::scene::World world;
    auto camera = world.CreateEntity("Main Camera");
    camera.Add<ax::scene::TransformComponent>();
    camera.Add<ax::scene::CameraComponent>();

    auto cube = world.CreateEntity("Cube");
    cube.Add<ax::scene::TransformComponent>();
    cube.Add<ax::scene::MeshRendererComponent>();
    auto* cubeTransform = cube.Get<ax::scene::TransformComponent>();
    REQUIRE(cubeTransform != nullptr);
    cubeTransform->position = glm::vec3(0.0f, 1.0f, 0.0f);

    nlohmann::json before;
    REQUIRE(ax::scene::WorldToJSON(world, before).ok());
    const std::string beforeDump = before.dump();

    ax::editor::PieController pie;
    std::string error;

    for (int i = 0; i < 20; ++i) {
        REQUIRE(pie.Start(world, &error));
        REQUIRE(pie.State() == ax::editor::PlayState::Playing);
        REQUIRE(pie.RuntimeWorld() != nullptr);
        REQUIRE(pie.RuntimeWorld()->EntityCount() == world.EntityCount());
        REQUIRE(pie.SnapshotJson() == beforeDump);

        // 修改运行时世界不应影响编辑世界。
        auto runtimeCube = pie.RuntimeWorld()->FindByUUID(cube.uuid);
        REQUIRE(runtimeCube.IsValid());
        auto* runtimeTransform = runtimeCube.Get<ax::scene::TransformComponent>();
        REQUIRE(runtimeTransform != nullptr);
        runtimeTransform->position = glm::vec3(5.0f, 0.0f, 0.0f);

        pie.Pause();
        REQUIRE(pie.IsPaused());
        pie.Resume();
        REQUIRE(pie.State() == ax::editor::PlayState::Playing);
        pie.Stop();
        REQUIRE_FALSE(pie.IsActive());
        REQUIRE(pie.RuntimeWorld() == nullptr);

        nlohmann::json after;
        REQUIRE(ax::scene::WorldToJSON(world, after).ok());
        REQUIRE(after.dump() == beforeDump);
        REQUIRE(world.FindByUUID(cube.uuid).IsValid());
        REQUIRE(world.FindByUUID(cube.uuid)
                    .Get<ax::scene::TransformComponent>()->position.y ==
                Catch::Approx(1.0f));
    }
}

TEST_CASE("PIE: refuses to start without camera", "[editor][pie]") {
    ax::scene::World world;
    world.CreateEntity("Empty");

    ax::editor::PieController pie;
    std::string error;
    REQUIRE_FALSE(pie.Start(world, &error));
    REQUIRE_FALSE(error.empty());
    REQUIRE_FALSE(pie.IsActive());
}

#if defined(AX_PHYSICS_AVAILABLE)
// M7 / AC-30：1000 实体 + 反复 PIE，要求无崩溃且运行时系统完全释放。
TEST_CASE("PIE: 1000-entity stability across repeated play-stop", "[editor][pie][m7][stability]") {
    ax::scene::World world;
    auto camera = world.CreateEntity("Main Camera");
    camera.Add<ax::scene::TransformComponent>();
    camera.Add<ax::scene::CameraComponent>();

    for (int i = 0; i < 950; ++i) {
        auto entity = world.CreateEntity("Entity_" + std::to_string(i));
        entity.Add<ax::scene::TransformComponent>();
    }
    for (int i = 0; i < 50; ++i) {
        auto entity = world.CreateEntity("Body_" + std::to_string(i));
        auto* transform = &entity.Add<ax::scene::TransformComponent>();
        transform->position = glm::vec3(static_cast<float>(i) * 0.5f, 1.0f, 0.0f);
        auto* body = &entity.Add<ax::scene::RigidBodyComponent>();
        body->motion = ax::scene::BodyMotionType::Dynamic;
        body->mass   = 1.0f;
        auto* collider = &entity.Add<ax::scene::ColliderComponent>();
        collider->shape  = ax::scene::ColliderShape::Sphere;
        collider->radius = 0.25f;
    }

    ax::editor::PieController pie;
    ax::editor::PieOptions options;
    options.nullAudio = true;
    options.physicsDebug = false;

    for (int cycle = 0; cycle < 10; ++cycle) {
        std::string error;
        REQUIRE(pie.Start(world, options, &error));
        REQUIRE(pie.PhysicsBodyCount() == 50);
        for (int frame = 0; frame < 30; ++frame) {
            pie.Tick(1.0f / 60.0f);
        }
        pie.Stop();
        REQUIRE(pie.PhysicsBodyCount() == 0);
        REQUIRE(pie.AudioActiveVoiceCount() == 0);
        REQUIRE(pie.LogicInstanceCount() == 0);
    }
}

// M7 / AC-29：反复 Play/Stop 后运行时系统计数归零，不残留刚体/声音/实例。
TEST_CASE("PIE: runtime systems reset across 20 play-stop cycles", "[editor][pie][m7]") {
    ax::scene::World world;
    auto camera = world.CreateEntity("Main Camera");
    camera.Add<ax::scene::TransformComponent>();
    camera.Add<ax::scene::CameraComponent>();

    auto ground = world.CreateEntity("Ground");
    ground.Add<ax::scene::TransformComponent>();
    ground.Add<ax::scene::RigidBodyComponent>();
    auto* groundCollider = &ground.Add<ax::scene::ColliderComponent>();
    groundCollider->halfExtents = glm::vec3(20.0f, 0.5f, 20.0f);
    groundCollider->offset      = glm::vec3(0.0f, -0.5f, 0.0f);

    auto ball = world.CreateEntity("Ball");
    auto* transform = &ball.Add<ax::scene::TransformComponent>();
    transform->position = glm::vec3(0.0f, 2.0f, 0.0f);
    auto* body = &ball.Add<ax::scene::RigidBodyComponent>();
    body->motion = ax::scene::BodyMotionType::Dynamic;
    auto* collider = &ball.Add<ax::scene::ColliderComponent>();
    collider->shape  = ax::scene::ColliderShape::Sphere;
    collider->radius = 0.5f;

    ax::editor::PieController pie;
    ax::editor::PieOptions options;
    options.nullAudio = true;
    options.physicsDebug = true;

    for (int cycle = 0; cycle < 20; ++cycle) {
        std::string error;
        REQUIRE(pie.Start(world, options, &error));
        REQUIRE(pie.PhysicsBodyCount() == 2);

        for (int frame = 0; frame < 60; ++frame) {
            pie.Tick(1.0f / 60.0f);
        }
        REQUIRE(pie.PhysicsStepCount() > 0);
        REQUIRE_FALSE(pie.DebugLines().empty());

        pie.Stop();
        REQUIRE_FALSE(pie.IsActive());
        REQUIRE(pie.PhysicsBodyCount() == 0);
        REQUIRE(pie.AudioActiveVoiceCount() == 0);
        REQUIRE(pie.LogicInstanceCount() == 0);
        REQUIRE(pie.DebugLines().empty());
    }
}
#endif


