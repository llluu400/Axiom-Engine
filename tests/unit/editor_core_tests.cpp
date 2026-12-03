#include "stringra/editor_core/BuiltinAssets.h"
#include "stringra/editor_core/CommandStack.h"
#include "stringra/editor_core/ConsoleLogSink.h"
#include "stringra/editor_core/EditorCameraController.h"
#include "stringra/editor_core/EditorCommands.h"
#include "stringra/editor_core/EditorContext.h"
#include "stringra/editor_core/Gizmo.h"
#include "stringra/editor_core/Picking.h"
#include "stringra/editor_core/PieController.h"
#include "stringra/editor_core/Project.h"
#include "stringra/editor_core/Selection.h"

#include "stringra/core/Log.h"
#include "stringra/core/Path.h"
#include "stringra/assets/AssetDatabase.h"
#include "stringra/scene/Serialization.h"
#include "stringra/scene/World.h"
#include "stringra/scene/components/AudioSourceComponent.h"
#include "stringra/scene/components/CameraComponent.h"
#include "stringra/scene/components/Hierarchy.h"
#include "stringra/scene/components/LightComponents.h"
#include "stringra/scene/components/LogicModuleComponent.h"
#include "stringra/scene/components/MeshRendererComponent.h"
#include "stringra/scene/components/PhysicsComponents.h"
#include "stringra/scene/components/TransformComponent.h"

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
                     ("stringra_m4_" + std::string(name) + "_" + std::to_string(stamp));
    std::filesystem::create_directories(dir);
    return dir.string();
}

} // namespace

// ===========================================================================
// Selection
// ===========================================================================

TEST_CASE("Selection: select replaces, add accumulates", "[editor]") {
    stringra::editor::Selection selection;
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
    REQUIRE(selection.Primary() == stringra::kInvalidEntityId);
}

TEST_CASE("Selection: toggle adds and removes", "[editor]") {
    stringra::editor::Selection selection;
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
    const std::string filePath = stringra::JoinPath(root, "demo.sgrproject.json");

    stringra::editor::Project project;
    project.SetName("Demo");
    project.SetDefaultScene("scenes/main.sgrscene.json");

    auto saveResult = project.Save(filePath);
    REQUIRE(saveResult.ok());

    auto loadResult = stringra::editor::Project::Load(filePath);
    REQUIRE(loadResult.ok());

    const auto& loaded = loadResult.value();
    REQUIRE(loaded.Name() == "Demo");
    REQUIRE(loaded.DefaultScene() == "scenes/main.sgrscene.json");
    REQUIRE(loaded.RootDirectory() == root);

    std::filesystem::remove_all(root);
}

TEST_CASE("Project: resolve rejects path escape", "[editor]") {
    const std::string root = MakeTempDir("resolve");
    const std::string filePath = stringra::JoinPath(root, "demo.sgrproject.json");

    stringra::editor::Project project;
    REQUIRE(project.Save(filePath).ok());
    auto loadResult = stringra::editor::Project::Load(filePath);
    REQUIRE(loadResult.ok());

    const auto& loaded = loadResult.value();
    auto inside = loaded.Resolve("scenes/main.sgrscene.json");
    REQUIRE(inside.ok());
    REQUIRE(stringra::NormalizePath(inside.value()).starts_with(root));

    auto escape = loaded.Resolve("../outside.json");
    REQUIRE_FALSE(escape.ok());

    std::filesystem::remove_all(root);
}

TEST_CASE("Project: recent projects accumulate and deduplicate", "[editor]") {
    const std::string configDir = MakeTempDir("config");
    const std::string oldConfig = stringra::editor::paths::ConfigDirectory();

    SetEnv("STRINGRA_EDITOR_CONFIG_DIR", configDir.c_str());
    const auto pathA = stringra::JoinPath(configDir, "a.sgrproject.json");
    const auto pathB = stringra::JoinPath(configDir, "b.sgrproject.json");

    REQUIRE(stringra::editor::PushRecentProject(pathA).ok());
    REQUIRE(stringra::editor::PushRecentProject(pathB).ok());
    REQUIRE(stringra::editor::PushRecentProject(pathA).ok());

    const auto recent = stringra::editor::LoadRecentProjects();
    REQUIRE(recent.size() == 2);
    REQUIRE(recent.front() == stringra::NormalizePath(pathA));

    UnsetEnv("STRINGRA_EDITOR_CONFIG_DIR");
    (void)oldConfig;
    std::filesystem::remove_all(configDir);
}

// ===========================================================================
// Paths
// ===========================================================================

TEST_CASE("Paths: STRINGRA_EDITOR_INI overrides layout ini path", "[editor]") {
    const std::string overridePath = MakeTempDir("ini") + "/custom_layout.ini";
    SetEnv("STRINGRA_EDITOR_INI", overridePath.c_str());
    REQUIRE(stringra::editor::paths::LayoutIniPath() == overridePath);
    UnsetEnv("STRINGRA_EDITOR_INI");

    const auto fallback = stringra::editor::paths::LayoutIniPath();
    REQUIRE_FALSE(fallback.empty());
    REQUIRE(fallback.find("editor_layout.ini") != std::string::npos);
}

// ===========================================================================
// ConsoleLogSink
// ===========================================================================

TEST_CASE("ConsoleLogSink: stores entries and filters by level", "[editor]") {
    stringra::editor::ConsoleLogSink sink;

    stringra::LogEntry info;
    info.level    = stringra::LogLevel::Info;
    info.category = "test";
    info.message  = "hello";
    sink.Write(info);

    stringra::LogEntry warn = info;
    warn.level   = stringra::LogLevel::Warn;
    warn.message = "careful";
    sink.Write(warn);

    REQUIRE(sink.Snapshot().size() == 2);
    REQUIRE(sink.SnapshotFiltered().size() == 2);

    sink.SetLevelFilter(stringra::LogLevel::Warn);
    const auto filtered = sink.SnapshotFiltered();
    REQUIRE(filtered.size() == 1);
    REQUIRE(filtered.front().message == "careful");
}

TEST_CASE("ConsoleLogSink: filters by category", "[editor]") {
    stringra::editor::ConsoleLogSink sink;

    stringra::LogEntry entry;
    entry.level = stringra::LogLevel::Info;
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
    stringra::editor::ConsoleLogSink sink;

    stringra::LogEntry entry;
    entry.level = stringra::LogLevel::Info;
    entry.category = "spam";
    for (std::size_t i = 0; i < stringra::editor::ConsoleLogSink::kMaxEntries + 100; ++i) {
        entry.message = "line " + std::to_string(i);
        sink.Write(entry);
    }

    const auto snapshot = sink.Snapshot();
    REQUIRE(snapshot.size() == stringra::editor::ConsoleLogSink::kMaxEntries);
    // 最早的 100 条已被丢弃
    REQUIRE(snapshot.front().message == "line 100");
}

TEST_CASE("ConsoleLogSink: concurrent writes stay consistent", "[editor]") {
    stringra::editor::ConsoleLogSink sink;

    constexpr int kThreads = 4;
    constexpr int kPerThread = 250;
    std::vector<std::thread> workers;
    workers.reserve(kThreads);
    for (int t = 0; t < kThreads; ++t) {
        workers.emplace_back([&sink, t] {
            stringra::LogEntry entry;
            entry.level = stringra::LogLevel::Info;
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
    stringra::editor::EditorCameraController camera;

    stringra::editor::CameraInputState input;
    input.leftMouseDown = true;
    input.altDown = true;
    input.mouseDeltaY = -10000.0f;
    camera.OnInput(input, 0.016f);
    REQUIRE(camera.PitchDeg() <= stringra::editor::EditorCameraController::kMaxPitchDeg);
    REQUIRE(camera.PitchDeg() >= stringra::editor::EditorCameraController::kMinPitchDeg);

    input.mouseDeltaY = 10000.0f;
    camera.OnInput(input, 0.016f);
    REQUIRE(camera.PitchDeg() >= stringra::editor::EditorCameraController::kMinPitchDeg);
    REQUIRE(camera.PitchDeg() <= stringra::editor::EditorCameraController::kMaxPitchDeg);
}

TEST_CASE("Camera: forward matches yaw and pitch", "[editor]") {
    stringra::editor::EditorCameraController camera;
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
    stringra::editor::EditorCameraController camera;
    camera.SetAngles(0.0f, 0.0f);
    camera.SetOrbitTarget(glm::vec3(0.0f));

    const glm::vec3 before = camera.Position();

    stringra::editor::CameraInputState input;
    input.rightMouseDown = true;
    input.keyW = true;
    camera.OnInput(input, 0.1f);

    const glm::vec3 after = camera.Position();
    REQUIRE(after.z < before.z);          // 前进 = -Z
    REQUIRE(std::abs(after.x - before.x) < 1e-4f);
}

TEST_CASE("Camera: focus sets distance from bounds radius", "[editor]") {
    stringra::editor::EditorCameraController camera;

    stringra::editor::Aabb bounds;
    bounds.min = glm::vec3(-4.0f, 0.0f, -4.0f);
    bounds.max = glm::vec3(4.0f, 2.0f, 4.0f);
    camera.FocusOn(bounds);

    REQUIRE(camera.FocusTarget() == glm::vec3(0.0f, 1.0f, 0.0f));
    REQUIRE(camera.Distance() >= stringra::editor::EditorCameraController::kMinDistance);
    REQUIRE(camera.Distance() <= stringra::editor::EditorCameraController::kMaxDistance);
}

TEST_CASE("Camera: scroll zoom changes distance within limits", "[editor]") {
    stringra::editor::EditorCameraController camera;
    camera.SetDistance(10.0f);

    stringra::editor::CameraInputState input;
    input.scrollDelta = 3.0f;   // 向上滚 → 拉近
    camera.OnInput(input, 0.016f);
    REQUIRE(camera.Distance() < 10.0f);

    input.scrollDelta = -30.0f; // 向下滚 → 拉远但受限
    camera.OnInput(input, 0.016f);
    REQUIRE(camera.Distance() <= stringra::editor::EditorCameraController::kMaxDistance);
}

// ===========================================================================
// BuiltinAssets
// ===========================================================================

TEST_CASE("BuiltinAssets: catalog ids are unique and meshes non-empty", "[editor]") {
    const auto& catalog = stringra::editor::BuiltinMeshCatalog();
    REQUIRE(catalog.size() == 4);

    std::set<stringra::EntityId> ids;
    for (const auto& info : catalog) {
        ids.insert(info.id);
        REQUIRE(info.id != stringra::kInvalidEntityId);
        REQUIRE_FALSE(info.name.empty());

        const auto mesh = stringra::editor::BuildBuiltinMesh(info.id);
        REQUIRE_FALSE(mesh.vertices.empty());
        REQUIRE_FALSE(mesh.indices.empty());
    }
    REQUIRE(ids.size() == catalog.size());
}

TEST_CASE("BuiltinAssets: lookup by name and id agree", "[editor]") {
    const auto* cube = stringra::editor::FindBuiltinMesh("Cube");
    REQUIRE(cube != nullptr);
    REQUIRE(stringra::editor::FindBuiltinMeshById(cube->id) == cube);
    REQUIRE(stringra::editor::FindBuiltinMesh("Unknown") == nullptr);
    REQUIRE(stringra::editor::FindBuiltinMeshById(stringra::kInvalidEntityId) == nullptr);
}

// ===========================================================================
// Picking（M5-1）
// ===========================================================================

namespace {

struct PickFixture {
    stringra::scene::World                                   world;
    std::unordered_map<stringra::EntityId, stringra::render::Mesh> meshes;
    stringra::editor::PickMeshLookup                         lookup;

    PickFixture() {
        const auto* cube = stringra::editor::FindBuiltinMesh("Cube");
        REQUIRE(cube != nullptr);
        meshes[cube->id] = stringra::editor::BuildBuiltinMesh(cube->id);
        lookup = [this](stringra::EntityId id) -> const stringra::render::Mesh* {
            auto it = meshes.find(id);
            return it == meshes.end() ? nullptr : &it->second;
        };
    }

    stringra::scene::Entity AddCube(const glm::vec3& position) {
        const auto* cube = stringra::editor::FindBuiltinMesh("Cube");
        auto entity = world.CreateEntity("Cube");
        auto& transform = entity.Add<stringra::scene::TransformComponent>();
        transform.position = position;
        auto& renderer = entity.Add<stringra::scene::MeshRendererComponent>();
        renderer.meshUuid     = cube->id;
        renderer.materialUuid = cube->id;
        return entity;
    }
};

} // namespace

TEST_CASE("Picking: center screen ray points forward", "[editor][picking]") {
    stringra::render::Camera camera;
    camera.position = glm::vec3(0.0f, 0.0f, 5.0f);
    camera.pitchDeg = 0.0f;
    camera.yawDeg   = 0.0f;

    const auto ray = stringra::editor::MakePickRay(camera, 16.0f / 9.0f, 800.0f, 450.0f, 1600.0f, 900.0f);
    REQUIRE(glm::length(ray.direction - glm::vec3(0.0f, 0.0f, -1.0f)) < 1e-4f);
    REQUIRE(glm::length(ray.origin - camera.position) < 1e-4f);
}

TEST_CASE("Picking: ray hits nearest cube", "[editor][picking]") {
    PickFixture fixture;
    auto near = fixture.AddCube(glm::vec3(0.0f, 0.0f, 0.0f));
    auto far  = fixture.AddCube(glm::vec3(0.0f, 0.0f, -3.0f));

    const stringra::editor::PickRay ray{glm::vec3(0.0f, 0.0f, 5.0f), glm::vec3(0.0f, 0.0f, -1.0f)};
    const auto hit = stringra::editor::PickEntity(fixture.world, ray, fixture.lookup);
    REQUIRE(hit.has_value());
    REQUIRE(hit->entity == near.uuid);
    REQUIRE(std::abs(hit->distance - 4.5f) < 1e-3f);

    fixture.world.DestroyEntity(far);
    fixture.world.ApplyPending();
}

TEST_CASE("Picking: ray miss returns nullopt", "[editor][picking]") {
    PickFixture fixture;
    fixture.AddCube(glm::vec3(0.0f, 0.0f, 0.0f));

    const stringra::editor::PickRay ray{glm::vec3(3.0f, 0.0f, 5.0f), glm::vec3(0.0f, 0.0f, -1.0f)};
    REQUIRE_FALSE(stringra::editor::PickEntity(fixture.world, ray, fixture.lookup).has_value());
}

TEST_CASE("Picking: non-mesh entities are skipped", "[editor][picking]") {
    stringra::scene::World world;
    auto empty = world.CreateEntity("Empty");
    empty.Add<stringra::scene::TransformComponent>();

    const stringra::editor::PickRay ray{glm::vec3(0.0f, 0.0f, 5.0f), glm::vec3(0.0f, 0.0f, -1.0f)};
    REQUIRE_FALSE(stringra::editor::PickEntity(world, ray, nullptr, 0.0f).has_value());
}

TEST_CASE("Picking: screen rect selects visible cubes", "[editor][picking]") {
    PickFixture fixture;
    fixture.AddCube(glm::vec3(-1.0f, 0.0f, 0.0f));
    fixture.AddCube(glm::vec3(1.0f, 0.0f, 0.0f));

    stringra::render::Camera camera;
    camera.position = glm::vec3(0.0f, 0.0f, 5.0f);
    camera.pitchDeg = 0.0f;
    camera.yawDeg   = 0.0f;

    const auto all = stringra::editor::PickEntitiesInScreenRect(
        fixture.world, camera, 1.0f, 0.0f, 0.0f, 400.0f, 400.0f, 400.0f, 400.0f,
        fixture.lookup);
    REQUIRE(all.size() == 2);

    const auto none = stringra::editor::PickEntitiesInScreenRect(
        fixture.world, camera, 1.0f, 0.0f, 380.0f, 40.0f, 400.0f, 400.0f, 400.0f,
        fixture.lookup);
    REQUIRE(none.empty());
}

// ===========================================================================
// 层级换父（M5-2）
// ===========================================================================

TEST_CASE("Hierarchy: reparent keeps world transform", "[editor][hierarchy]") {
    stringra::scene::World world;

    auto oldParent = world.CreateEntity("OldParent");
    auto& oldTransform = oldParent.Add<stringra::scene::TransformComponent>();
    oldTransform.position = glm::vec3(1.0f, 2.0f, 3.0f);
    oldTransform.rotation = glm::quat(glm::radians(glm::vec3(0.0f, 45.0f, 0.0f)));

    auto child = world.CreateEntity("Child");
    auto& childTransform = child.Add<stringra::scene::TransformComponent>();
    childTransform.position = glm::vec3(0.5f, -1.0f, 2.0f);
    childTransform.scale    = glm::vec3(2.0f, 3.0f, 0.5f);
    world.SetParent(child, oldParent);

    auto newParent = world.CreateEntity("NewParent");
    auto& newTransform = newParent.Add<stringra::scene::TransformComponent>();
    newTransform.position = glm::vec3(-4.0f, 1.0f, 0.5f);
    newTransform.rotation = glm::quat(glm::radians(glm::vec3(10.0f, -20.0f, 30.0f)));

    const glm::mat4 before         = stringra::editor::ComputeEntityWorldMatrix(world, child);
    const glm::mat4 newParentWorld = stringra::editor::ComputeEntityWorldMatrix(world, newParent);
    const glm::mat4 local          = stringra::editor::ComputeLocalMatrixUnderParent(before, newParentWorld);

    world.SetParent(child, newParent);

    glm::vec3 position(0.0f);
    glm::quat rotation(1.0f, 0.0f, 0.0f, 0.0f);
    glm::vec3 scale(1.0f);
    REQUIRE(stringra::editor::DecomposeTRS(local, position, rotation, scale));
    auto* transform = child.Get<stringra::scene::TransformComponent>();
    REQUIRE(transform != nullptr);
    transform->position = position;
    transform->rotation = rotation;
    transform->scale    = scale;

    const glm::mat4 after = stringra::editor::ComputeEntityWorldMatrix(world, child);
    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 4; ++row) {
            REQUIRE(std::abs(after[column][row] - before[column][row]) < 1e-4f);
        }
    }
}

TEST_CASE("Hierarchy: unparent keeps world transform", "[editor][hierarchy]") {
    stringra::scene::World world;

    auto parent = world.CreateEntity("Parent");
    auto& parentTransform = parent.Add<stringra::scene::TransformComponent>();
    parentTransform.position = glm::vec3(2.0f, 10.0f, -1.0f);
    parentTransform.rotation = glm::quat(glm::radians(glm::vec3(0.0f, 90.0f, 0.0f)));

    auto child = world.CreateEntity("Child");
    child.Add<stringra::scene::TransformComponent>();
    world.SetParent(child, parent);

    const glm::mat4 before = stringra::editor::ComputeEntityWorldMatrix(world, child);
    const glm::mat4 local  = stringra::editor::ComputeLocalMatrixUnderParent(before, glm::mat4(1.0f));

    world.DetachFromParent(child);

    glm::vec3 position(0.0f);
    glm::quat rotation(1.0f, 0.0f, 0.0f, 0.0f);
    glm::vec3 scale(1.0f);
    REQUIRE(stringra::editor::DecomposeTRS(local, position, rotation, scale));
    auto* transform = child.Get<stringra::scene::TransformComponent>();
    REQUIRE(transform != nullptr);
    transform->position = position;
    transform->rotation = rotation;
    transform->scale    = scale;

    const glm::mat4 after = stringra::editor::ComputeEntityWorldMatrix(world, child);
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
    REQUIRE_FALSE(stringra::editor::DecomposeTRS(zeroScale, position, rotation, scale));
}

// ===========================================================================
// 示例项目（M4 手工验收依赖这份场景）
// ===========================================================================

TEST_CASE("Sample project and scene load", "[editor][sample]") {
    const std::string projectPath =
        stringra::JoinPath(STRINGRA_SOURCE_DIR, "samples/minimal/minimal.sgrproject.json");

    auto projectResult = stringra::editor::Project::Load(projectPath);
    REQUIRE(projectResult.ok());
    const auto& project = projectResult.value();
    REQUIRE(project.Name() == "Stringra Minimal");
    REQUIRE(project.DefaultScene() == "scenes/main.sgrscene.json");

    auto scenePathResult = project.Resolve(project.DefaultScene());
    REQUIRE(scenePathResult.ok());

    stringra::scene::World world;
    REQUIRE(stringra::scene::LoadScene(world, scenePathResult.value()).ok());
    REQUIRE(world.EntityCount() == 7);

    REQUIRE(world.Registry().view<stringra::scene::DirectionalLightComponent>().size() == 1);
    REQUIRE(world.Registry().view<stringra::scene::PointLightComponent>().size() == 1);
    REQUIRE(world.Registry().view<stringra::scene::MeshRendererComponent>().size() == 4);

    // M7：示例场景同时覆盖物理、音频监听与逻辑模块。
    REQUIRE(world.Registry().view<stringra::scene::RigidBodyComponent>().size() == 3);
    REQUIRE(world.Registry().view<stringra::scene::ColliderComponent>().size() == 3);
    REQUIRE(world.Registry().view<stringra::scene::AudioListenerComponent>().size() == 1);
    REQUIRE(world.Registry().view<stringra::scene::LogicModuleComponent>().size() == 1);

    // 内置网格 UUID 必须能在目录中找到，否则渲染会回退
    for (auto handle : world.Registry().view<stringra::scene::MeshRendererComponent>()) {
        const auto* mr = world.Registry().try_get<stringra::scene::MeshRendererComponent>(handle);
        REQUIRE(mr != nullptr);
        REQUIRE(stringra::editor::FindBuiltinMeshById(mr->meshUuid) != nullptr);
    }
}

// ===========================================================================
// M8 示例项目 hello_scene（AC-21）
// ===========================================================================

TEST_CASE("Hello scene loads with physics, audio and logic", "[editor][sample][m8]") {
    const std::string projectPath =
        stringra::JoinPath(STRINGRA_SOURCE_DIR, "samples/hello_scene/hello_scene.sgrproj");

    auto projectResult = stringra::editor::Project::Load(projectPath);
    REQUIRE(projectResult.ok());
    const auto& project = projectResult.value();
    REQUIRE(project.Name() == "Stringra Hello Scene");

    auto scenePathResult = project.Resolve(project.DefaultScene());
    REQUIRE(scenePathResult.ok());

    stringra::scene::World world;
    REQUIRE(stringra::scene::LoadScene(world, scenePathResult.value()).ok());
    REQUIRE(world.EntityCount() == 13);

    REQUIRE(world.Registry().view<stringra::scene::DirectionalLightComponent>().size() == 1);
    REQUIRE(world.Registry().view<stringra::scene::PointLightComponent>().size() == 1);
    REQUIRE(world.Registry().view<stringra::scene::CameraComponent>().size() == 1);
    REQUIRE(world.Registry().view<stringra::scene::RigidBodyComponent>().size() == 8);
    REQUIRE(world.Registry().view<stringra::scene::ColliderComponent>().size() == 8);
    REQUIRE(world.Registry().view<stringra::scene::AudioSourceComponent>().size() == 1);
    REQUIRE(world.Registry().view<stringra::scene::AudioListenerComponent>().size() == 1);
    REQUIRE(world.Registry().view<stringra::scene::LogicModuleComponent>().size() == 1);

    // 贴图材质与音频资产必须在 .meta 中声明为项目资产。
    stringra::AssetDatabase assets;
    assets.SetProjectRoot(project.RootDirectory());
    REQUIRE(assets.Rescan().ok());
    REQUIRE(assets.FindByPath("assets/textures/checker.png").has_value());
    REQUIRE(assets.FindByPath("assets/materials/checker.sgrmat").has_value());
    REQUIRE(assets.FindByPath("assets/audio/tone.wav").has_value());
    REQUIRE(assets.Find(0xc100000000000002ull) != nullptr);
}

// ===========================================================================
// M8 性能基线 fixture（AC-25 / AC-30）
// ===========================================================================

TEST_CASE("Perf fixture loads 500 entities with ~1M triangles", "[editor][perf][m8]") {
    const std::string projectPath =
        stringra::JoinPath(STRINGRA_SOURCE_DIR, "tests/fixtures/perf.sgrproj");
    auto projectResult = stringra::editor::Project::Load(projectPath);
    REQUIRE(projectResult.ok());

    auto scenePath = projectResult.value().Resolve("scenes/perf_500.sgrscene.json");
    REQUIRE(scenePath.ok());

    stringra::scene::World world;
    REQUIRE(stringra::scene::LoadScene(world, scenePath.value()).ok());
    REQUIRE(world.EntityCount() == 506);
    REQUIRE(world.Registry().view<stringra::scene::MeshRendererComponent>().size() == 500);
    REQUIRE(world.Registry().view<stringra::scene::DirectionalLightComponent>().size() == 1);
    REQUIRE(world.Registry().view<stringra::scene::PointLightComponent>().size() == 4);
}

// ===========================================================================
// M6-1 命令栈（AC-12）
// ===========================================================================

namespace {

struct CommandFixture {
    stringra::scene::World                world;
    stringra::editor::Selection           selection;
    stringra::editor::CommandStack        commands;
    stringra::editor::EditorContext       ctx;

    CommandFixture() {
        ctx.editorWorld = &world;
        ctx.selection   = &selection;
        ctx.commands    = &commands;
    }
};

class CountingCommand final : public stringra::editor::ICommand {
public:
    CountingCommand(int& value, int delta, std::string name = "Count")
        : value_(value), delta_(delta), name_(std::move(name)) {}

    std::string_view GetName() const override { return name_; }
    void Execute(stringra::editor::EditorContext&) override { value_ += delta_; }
    void Undo(stringra::editor::EditorContext&) override { value_ -= delta_; }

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
    REQUIRE(f.commands.Count() == stringra::editor::CommandStack::kMaxDepth);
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
    entity.Add<stringra::scene::TransformComponent>();

    const auto origin = stringra::editor::CaptureTransform(f.world, entity.uuid);

    auto afterFirst = origin;
    afterFirst.position = glm::vec3(1.0f, 0.0f, 0.0f);
    afterFirst.Apply(f.world, entity.uuid);
    f.commands.PushExecuted(
        f.ctx, std::make_unique<stringra::editor::TransformCommand>(
                   entity.uuid, origin, afterFirst, "Move Entity"));

    auto afterSecond = afterFirst;
    afterSecond.position = glm::vec3(2.0f, 0.0f, 0.0f);
    afterSecond.Apply(f.world, entity.uuid);
    f.commands.PushExecuted(
        f.ctx, std::make_unique<stringra::editor::TransformCommand>(
                   entity.uuid, afterFirst, afterSecond, "Move Entity"));

    REQUIRE(f.commands.Count() == 1);
    REQUIRE(f.commands.GetUndoName() == "Move Entity");

    REQUIRE(f.commands.Undo(f.ctx));
    const auto restored = stringra::editor::CaptureTransform(f.world, entity.uuid);
    REQUIRE(restored.position.x == Catch::Approx(0.0f));

    REQUIRE(f.commands.Redo(f.ctx));
    const auto redone = stringra::editor::CaptureTransform(f.world, entity.uuid);
    REQUIRE(redone.position.x == Catch::Approx(2.0f));
}

TEST_CASE("CommandStack: AC-12 edit sequence undo/redo", "[editor][command]") {
    CommandFixture f;

    auto parent = f.world.CreateEntity("Parent");
    parent.Add<stringra::scene::TransformComponent>();
    parent.Add<stringra::scene::MeshRendererComponent>();
    const std::size_t initialCount = f.world.EntityCount();

    stringra::render::Material material;
    material.albedo = glm::vec3(0.8f, 0.8f, 0.8f);
    f.ctx.materialLookup = [&material](stringra::AssetId) -> stringra::render::Material* {
        return &material;
    };

    // 1) 创建实体
    stringra::editor::CreateEntityDesc desc;
    desc.name   = "Cube";
    desc.meshId = 0x1234;
    auto createCommand = std::make_unique<stringra::editor::CreateEntityCommand>(desc);
    const stringra::EntityId createdId = createCommand->CreatedEntity();
    f.commands.Execute(f.ctx, std::move(createCommand));
    REQUIRE(f.world.FindByUUID(createdId).IsValid());
    REQUIRE(f.commands.GetUndoName() == "Create Cube");

    // 2) 改 Transform（模拟直接编辑后入栈）
    const auto beforeTransform = stringra::editor::CaptureTransform(f.world, createdId);
    auto afterTransform = beforeTransform;
    afterTransform.position = glm::vec3(1.0f, 2.0f, 3.0f);
    afterTransform.Apply(f.world, createdId);
    f.commands.PushExecuted(
        f.ctx, std::make_unique<stringra::editor::TransformCommand>(
                   createdId, beforeTransform, afterTransform, "Move Entity"));
    REQUIRE(f.commands.GetUndoName() == "Move Entity");

    // 3) 改材质颜色
    const glm::vec3 colorBefore = material.albedo;
    const glm::vec3 colorAfter(1.0f, 0.2f, 0.1f);
    material.albedo = colorAfter;
    f.commands.PushExecuted(
        f.ctx, std::make_unique<stringra::editor::MaterialAlbedoCommand>(
                   desc.meshId, colorBefore, colorAfter));
    REQUIRE(f.commands.GetUndoName() == "Change Material Color");

    // 4) 重命名
    auto created = f.world.FindByUUID(createdId);
    const std::string nameBefore = created.GetName();
    created.SetName("Renamed");
    f.commands.PushExecuted(
        f.ctx, std::make_unique<stringra::editor::RenameEntityCommand>(
                   createdId, nameBefore, "Renamed"));
    REQUIRE(f.commands.GetUndoName() == "Rename Entity");

    // 5) 改父子
    const auto beforeReparent = stringra::editor::CaptureTransform(f.world, createdId);
    f.world.SetParent(f.world.FindByUUID(createdId), parent);
    const auto afterReparent = stringra::editor::CaptureTransform(f.world, createdId);
    f.commands.PushExecuted(
        f.ctx, std::make_unique<stringra::editor::ReparentEntityCommand>(
                   createdId, stringra::kInvalidEntityId, parent.uuid,
                   beforeReparent, afterReparent));
    REQUIRE(f.commands.GetUndoName() == "Reparent Entity");
    REQUIRE(f.world.GetParent(f.world.FindByUUID(createdId)).uuid == parent.uuid);

    // 6) 删除实体
    nlohmann::json snapshot;
    REQUIRE(stringra::scene::EntitiesToJSON(f.world, {createdId}, snapshot).ok());
    f.commands.Execute(
        f.ctx, std::make_unique<stringra::editor::DeleteEntitiesCommand>(
                   snapshot, std::vector<stringra::EntityId>{createdId},
                   std::vector<stringra::EntityId>{createdId}));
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
    REQUIRE(stringra::editor::CaptureTransform(f.world, createdId).position.x ==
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
    stringra::scene::World world;
    auto outer = world.CreateEntity("Outer");
    outer.Add<stringra::scene::TransformComponent>();
    auto group = world.CreateEntity("Group");
    group.Add<stringra::scene::TransformComponent>();
    auto child = world.CreateEntity("Child");
    child.Add<stringra::scene::TransformComponent>();
    world.SetParent(group, outer);
    world.SetParent(child, group);
    const auto childId = child.uuid;
    const std::size_t initialCount = world.EntityCount();

    nlohmann::json snapshot;
    REQUIRE(stringra::scene::EntitiesToJSON(world, {group.uuid}, snapshot).ok());
    REQUIRE(snapshot["entities"].size() == 2);

    world.DestroyEntity(group);
    world.ApplyPending();
    REQUIRE(world.EntityCount() == initialCount - 2);

    std::vector<stringra::EntityId> roots;
    REQUIRE(stringra::scene::EntitiesFromJSON(snapshot, world, &roots).ok());
    REQUIRE(roots.size() == 1);
    REQUIRE(world.EntityCount() == initialCount);
    REQUIRE(world.FindByUUID(childId).IsValid());
    REQUIRE(world.GetParent(world.FindByUUID(group.uuid)).uuid == outer.uuid);
    REQUIRE(world.GetParent(world.FindByUUID(childId)).uuid == group.uuid);

    // 同一快照重复追加应明确失败，而不是产生重复 UUID 实体。
    auto duplicate = stringra::scene::EntitiesFromJSON(snapshot, world, nullptr);
    REQUIRE_FALSE(duplicate.ok());
    REQUIRE(duplicate.error().code == stringra::ErrorCode::AlreadyExists);
}

// ===========================================================================
// M6-4 Gizmo 数学（AC-11）
// ===========================================================================

TEST_CASE("Gizmo: projection and axis picking", "[editor][gizmo]") {
    stringra::render::Camera camera;
    camera.position = glm::vec3(0.0f, 0.0f, 5.0f);

    const auto center = stringra::editor::ProjectToScreen(
        camera, 1.0f, glm::vec3(0.0f, 0.0f, 0.0f), 800.0f, 600.0f);
    REQUIRE(center.has_value());
    REQUIRE(center->x == Catch::Approx(400.0f).margin(0.5f));
    REQUIRE(center->y == Catch::Approx(300.0f).margin(0.5f));

    stringra::editor::GizmoLayout layout;
    layout.origin = glm::vec3(0.0f);
    const auto screens = stringra::editor::BuildAxisScreens(
        camera, 1.0f, layout, 800.0f, 600.0f, 90.0f);
    REQUIRE(screens.size() == 3);

    for (const auto& screen : screens) {
        if (screen.axis == stringra::editor::GizmoAxis::Z) continue;  // 朝向相机，退化
        const glm::vec2 mouse = (screen.start + screen.end) * 0.5f;
        const auto picked = stringra::editor::PickGizmoAxis(
            camera, 1.0f, layout, 800.0f, 600.0f, mouse, 8.0f);
        REQUIRE(picked == screen.axis);
    }

    const auto miss = stringra::editor::PickGizmoAxis(
        camera, 1.0f, layout, 800.0f, 600.0f, glm::vec2(5.0f, 5.0f), 8.0f);
    REQUIRE(miss == stringra::editor::GizmoAxis::None);
}

TEST_CASE("Gizmo: snap steps are 0.25m / 15deg / 0.1", "[editor][gizmo]") {
    REQUIRE(stringra::editor::SnapScalar(0.26f, stringra::editor::kGizmoTranslateSnap) ==
            Catch::Approx(0.25f));
    REQUIRE(stringra::editor::SnapScalar(-0.26f, stringra::editor::kGizmoTranslateSnap) ==
            Catch::Approx(-0.25f));
    REQUIRE(stringra::editor::SnapScalar(16.0f, stringra::editor::kGizmoRotateSnapDeg) ==
            Catch::Approx(15.0f));
    REQUIRE(stringra::editor::SnapScalar(0.14f, stringra::editor::kGizmoScaleSnap) ==
            Catch::Approx(0.1f));
}

TEST_CASE("Gizmo: ray-plane drag along axis", "[editor][gizmo]") {
    stringra::editor::PickRay ray;
    ray.origin    = glm::vec3(10.0f, 0.0f, 5.0f);
    ray.direction = glm::vec3(0.0f, 0.0f, -1.0f);

    const auto hit = stringra::editor::IntersectRayPlane(
        ray, glm::vec3(0.0f), glm::vec3(0.0f, 0.0f, 1.0f));
    REQUIRE(hit.has_value());
    REQUIRE(hit->x == Catch::Approx(10.0f));
    REQUIRE(hit->z == Catch::Approx(0.0f));

    const auto drag = stringra::editor::ComputeTranslateDelta(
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

    const auto local = stringra::editor::BuildGizmoLayout(world, stringra::editor::GizmoSpace::Local);
    REQUIRE(local.origin.x == Catch::Approx(1.0f));
    REQUIRE(local.origin.y == Catch::Approx(2.0f));
    REQUIRE(glm::length(local.axis[0] - glm::vec3(0.0f, 0.0f, -1.0f)) ==
            Catch::Approx(0.0f).margin(1e-4f));
    REQUIRE(glm::length(local.axis[1] - glm::vec3(0.0f, 1.0f, 0.0f)) ==
            Catch::Approx(0.0f).margin(1e-4f));

    const auto global = stringra::editor::BuildGizmoLayout(world, stringra::editor::GizmoSpace::World);
    REQUIRE(glm::length(global.axis[0] - glm::vec3(1.0f, 0.0f, 0.0f)) ==
            Catch::Approx(0.0f).margin(1e-4f));
}

TEST_CASE("Gizmo: rotate and scale screen math", "[editor][gizmo]") {
    REQUIRE(stringra::editor::ComputeScreenAngleDelta(
                glm::vec2(0.0f), glm::vec2(1.0f, 0.0f), glm::vec2(0.0f, 1.0f)) ==
            Catch::Approx(90.0f));

    REQUIRE(stringra::editor::ComputeScaleFactor(
                glm::vec2(0.0f), glm::vec2(100.0f, 0.0f),
                glm::vec2(0.0f), glm::vec2(100.0f, 0.0f)) ==
            Catch::Approx(2.0f));
    REQUIRE(stringra::editor::DistancePointSegment2D(
                glm::vec2(0.0f, 5.0f), glm::vec2(-10.0f, 0.0f), glm::vec2(10.0f, 0.0f)) ==
            Catch::Approx(5.0f));
}

// ===========================================================================
// M6-5 PIE 状态机（AC-16）
// ===========================================================================

TEST_CASE("PIE: snapshot isolation across play/pause/stop", "[editor][pie]") {
    stringra::scene::World world;
    auto camera = world.CreateEntity("Main Camera");
    camera.Add<stringra::scene::TransformComponent>();
    camera.Add<stringra::scene::CameraComponent>();

    auto cube = world.CreateEntity("Cube");
    cube.Add<stringra::scene::TransformComponent>();
    cube.Add<stringra::scene::MeshRendererComponent>();
    auto* cubeTransform = cube.Get<stringra::scene::TransformComponent>();
    REQUIRE(cubeTransform != nullptr);
    cubeTransform->position = glm::vec3(0.0f, 1.0f, 0.0f);

    nlohmann::json before;
    REQUIRE(stringra::scene::WorldToJSON(world, before).ok());
    const std::string beforeDump = before.dump();

    stringra::editor::PieController pie;
    std::string error;

    for (int i = 0; i < 20; ++i) {
        REQUIRE(pie.Start(world, &error));
        REQUIRE(pie.State() == stringra::editor::PlayState::Playing);
        REQUIRE(pie.RuntimeWorld() != nullptr);
        REQUIRE(pie.RuntimeWorld()->EntityCount() == world.EntityCount());
        REQUIRE(pie.SnapshotJson() == beforeDump);

        // 修改运行时世界不应影响编辑世界。
        auto runtimeCube = pie.RuntimeWorld()->FindByUUID(cube.uuid);
        REQUIRE(runtimeCube.IsValid());
        auto* runtimeTransform = runtimeCube.Get<stringra::scene::TransformComponent>();
        REQUIRE(runtimeTransform != nullptr);
        runtimeTransform->position = glm::vec3(5.0f, 0.0f, 0.0f);

        pie.Pause();
        REQUIRE(pie.IsPaused());
        pie.Resume();
        REQUIRE(pie.State() == stringra::editor::PlayState::Playing);
        pie.Stop();
        REQUIRE_FALSE(pie.IsActive());
        REQUIRE(pie.RuntimeWorld() == nullptr);

        nlohmann::json after;
        REQUIRE(stringra::scene::WorldToJSON(world, after).ok());
        REQUIRE(after.dump() == beforeDump);
        REQUIRE(world.FindByUUID(cube.uuid).IsValid());
        REQUIRE(world.FindByUUID(cube.uuid)
                    .Get<stringra::scene::TransformComponent>()->position.y ==
                Catch::Approx(1.0f));
    }
}

TEST_CASE("PIE: refuses to start without camera", "[editor][pie]") {
    stringra::scene::World world;
    world.CreateEntity("Empty");

    stringra::editor::PieController pie;
    std::string error;
    REQUIRE_FALSE(pie.Start(world, &error));
    REQUIRE_FALSE(error.empty());
    REQUIRE_FALSE(pie.IsActive());
}

#if defined(STRINGRA_PHYSICS_AVAILABLE)
// M7 / AC-30：1000 实体 + 反复 PIE，要求无崩溃且运行时系统完全释放。
TEST_CASE("PIE: 1000-entity stability across repeated play-stop", "[editor][pie][m7][stability]") {
    stringra::scene::World world;
    auto camera = world.CreateEntity("Main Camera");
    camera.Add<stringra::scene::TransformComponent>();
    camera.Add<stringra::scene::CameraComponent>();

    for (int i = 0; i < 950; ++i) {
        auto entity = world.CreateEntity("Entity_" + std::to_string(i));
        entity.Add<stringra::scene::TransformComponent>();
    }
    for (int i = 0; i < 50; ++i) {
        auto entity = world.CreateEntity("Body_" + std::to_string(i));
        auto* transform = &entity.Add<stringra::scene::TransformComponent>();
        transform->position = glm::vec3(static_cast<float>(i) * 0.5f, 1.0f, 0.0f);
        auto* body = &entity.Add<stringra::scene::RigidBodyComponent>();
        body->motion = stringra::scene::BodyMotionType::Dynamic;
        body->mass   = 1.0f;
        auto* collider = &entity.Add<stringra::scene::ColliderComponent>();
        collider->shape  = stringra::scene::ColliderShape::Sphere;
        collider->radius = 0.25f;
    }

    stringra::editor::PieController pie;
    stringra::editor::PieOptions options;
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
    stringra::scene::World world;
    auto camera = world.CreateEntity("Main Camera");
    camera.Add<stringra::scene::TransformComponent>();
    camera.Add<stringra::scene::CameraComponent>();

    auto ground = world.CreateEntity("Ground");
    ground.Add<stringra::scene::TransformComponent>();
    ground.Add<stringra::scene::RigidBodyComponent>();
    auto* groundCollider = &ground.Add<stringra::scene::ColliderComponent>();
    groundCollider->halfExtents = glm::vec3(20.0f, 0.5f, 20.0f);
    groundCollider->offset      = glm::vec3(0.0f, -0.5f, 0.0f);

    auto ball = world.CreateEntity("Ball");
    auto* transform = &ball.Add<stringra::scene::TransformComponent>();
    transform->position = glm::vec3(0.0f, 2.0f, 0.0f);
    auto* body = &ball.Add<stringra::scene::RigidBodyComponent>();
    body->motion = stringra::scene::BodyMotionType::Dynamic;
    auto* collider = &ball.Add<stringra::scene::ColliderComponent>();
    collider->shape  = stringra::scene::ColliderShape::Sphere;
    collider->radius = 0.5f;

    stringra::editor::PieController pie;
    stringra::editor::PieOptions options;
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


