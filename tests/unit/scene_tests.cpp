#include <stringra/scene/World.h>
#include <stringra/scene/Serialization.h>
#include <stringra/scene/components/TransformComponent.h>
#include <stringra/scene/components/MeshRendererComponent.h>
#include <stringra/scene/components/LightComponents.h>
#include <stringra/scene/components/CameraComponent.h>
#include <stringra/core/Log.h>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <iostream>

using namespace stringra::scene;
using namespace Catch::Matchers;

// 测试不依赖日志初始化；Log.h 被 Serialization.cpp 引入，但 Warn 宏在 Log::GetLevel() 低于 Warn 时直接返回，不会触发 Initialize。
// （catch_discover_tests 阶段还没 main()，静态初始化顺序可能踩 stringra_core 内部全局状态。）

// ===========================================================================
TEST_CASE("World CreateEntity → EntityCount 正确递增", "[scene]") {
    World w;
    REQUIRE(w.EntityCount() == 0);

    Entity e1 = w.CreateEntity("A");
    REQUIRE(w.EntityCount() == 1);
    REQUIRE(e1.IsValid());
    REQUIRE(e1.GetName() == "A");
    REQUIRE(e1.uuid != stringra::kInvalidEntityId);
    REQUIRE(w.FindByUUID(e1.uuid).IsValid());

    Entity e2 = w.CreateEntity("B");
    REQUIRE(w.EntityCount() == 2);
    REQUIRE(e2.uuid != e1.uuid);
}

TEST_CASE("Entity DestroyEntity 后实体消失且 UUID 查不到", "[scene]") {
    World w;
    Entity e = w.CreateEntity("X");
    REQUIRE(w.FindByUUID(e.uuid).IsValid());

    w.DestroyEntity(e);
    w.ApplyPending();  // P-08 帧边界
    REQUIRE(w.EntityCount() == 0);
    REQUIRE_FALSE(w.FindByUUID(e.uuid).IsValid());
    REQUIRE_FALSE(e.IsValid());  // 悬挂句柄
}

TEST_CASE("层级 SetParent 双向一致", "[scene]") {
    World w;
    Entity parent = w.CreateEntity("Parent");
    Entity child  = w.CreateEntity("Child");

    REQUIRE(w.ChildCount(parent) == 0);
    w.SetParent(child, parent);
    REQUIRE(w.ChildCount(parent) == 1);
    REQUIRE(w.GetChildren(parent).size() == 1);
    REQUIRE(w.GetChildren(parent)[0].handle == child.handle);
    REQUIRE(w.GetParent(child).handle == parent.handle);

    // Detach
    w.DetachFromParent(child);
    REQUIRE(w.ChildCount(parent) == 0);
    REQUIRE(w.GetParent(child).handle == entt::entity(entt::null));
}

TEST_CASE("SetParent 拒绝循环引用", "[scene]") {
    World w;
    Entity a = w.CreateEntity("A");
    Entity b = w.CreateEntity("B");
    Entity c = w.CreateEntity("C");

    // A → B → C
    w.SetParent(b, a);
    w.SetParent(c, b);
    REQUIRE(w.GetParent(b).handle == a.handle);
    REQUIRE(w.GetParent(c).handle == b.handle);

    // 试图让 A 成为 C 的子节点 → 循环，应该被拒绝
    w.SetParent(a, c);
    // A 的 parent 应该还是 null（没被改掉）
    REQUIRE(w.GetParent(a).handle == entt::entity(entt::null));
    // B→A 和 C→B 的关系保持不变
    REQUIRE(w.GetParent(b).handle == a.handle);
    REQUIRE(w.GetParent(c).handle == b.handle);
}

TEST_CASE("深拷贝 PIE 隔离：克隆后互不影响", "[scene][pie]") {
    World original;
    Entity e = original.CreateEntity("Proto");
    e.Add<TransformComponent>().position = glm::vec3(3.0f, 4.0f, 5.0f);
    e.Add<DirectionalLightComponent>().intensity = 2.0f;

    World cloned = original;

    REQUIRE(cloned.EntityCount() == 1);

    // 克隆后 uuid 应该**沿用原值**（World 拷贝不重新生成 UUID）
    REQUIRE(cloned.FindByUUID(e.uuid).IsValid());

    Entity clonedE = cloned.FindByUUID(e.uuid);
    auto* clonedXform = clonedE.Get<TransformComponent>();
    REQUIRE(clonedXform != nullptr);
    REQUIRE_THAT(clonedXform->position.x, WithinAbs(3.0f, 1e-5f));

    // 改克隆版 → 原版不变
    clonedXform->position.x = 99.0f;
    auto* origXform = e.Get<TransformComponent>();
    REQUIRE_THAT(origXform->position.x, WithinAbs(3.0f, 1e-5f));
    REQUIRE_THAT(clonedE.Get<TransformComponent>()->position.x, WithinAbs(99.0f, 1e-5f));
}

TEST_CASE("组件 Add/Get/Has 在 entt registry 正常工作", "[scene][components]") {
    World w;
    Entity e = w.CreateEntity();

    REQUIRE_FALSE(e.Has<TransformComponent>());
    auto& xform = e.Add<TransformComponent>();
    REQUIRE(e.Has<TransformComponent>());

    xform.position = glm::vec3(1.0f, 2.0f, 3.0f);
    auto* got = e.Get<TransformComponent>();
    REQUIRE(got != nullptr);
    REQUIRE(got->position == glm::vec3(1.0f, 2.0f, 3.0f));

    REQUIRE_FALSE(e.Has<CameraComponent>());
}

TEST_CASE("序列化 JSON 往返：基础实体 + 组件", "[scene][serialization]") {
    World w;
    Entity cam = w.CreateEntity("Main Camera");
    cam.Add<TransformComponent>().position = glm::vec3(0.0f, 5.0f, 10.0f);
    cam.Add<CameraComponent>().fovYDeg = 60.0f;

    Entity ground = w.CreateEntity("Ground");
    ground.Add<TransformComponent>().scale = glm::vec3(50.0f, 1.0f, 50.0f);
    ground.Add<MeshRendererComponent>().meshUuid = 0xAABBCC;

    nlohmann::json j;
    auto wr = stringra::scene::WorldToJSON(w, j);
    if (!wr.ok()) {
        std::cerr << "WorldToJSON error: " << wr.error().message << " | " << wr.error().context << std::endl;
    }
    REQUIRE(wr.ok());
    REQUIRE(j["entities"].is_array());
    REQUIRE(j["entities"].size() == 2);

    // 再反序列化到新 World
    World loaded;
    auto result = stringra::scene::WorldFromJSON(j, loaded);
    REQUIRE(result.ok());
    REQUIRE(loaded.EntityCount() == 2);

    // FindByUUID 应该命中
    REQUIRE(loaded.FindByUUID(cam.uuid).IsValid());
    REQUIRE(loaded.FindByUUID(ground.uuid).IsValid());

    // 组件值保留
    auto loadedCam = loaded.FindByUUID(cam.uuid);
    REQUIRE(loadedCam.GetName() == "Main Camera");
    REQUIRE_THAT(loadedCam.Get<TransformComponent>()->position.z, WithinAbs(10.0f, 1e-5f));
    REQUIRE_THAT(loadedCam.Get<CameraComponent>()->fovYDeg, WithinAbs(60.0f, 1e-5f));

    auto loadedGround = loaded.FindByUUID(ground.uuid);
    REQUIRE_THAT(loadedGround.Get<TransformComponent>()->scale.x, WithinAbs(50.0f, 1e-5f));
    REQUIRE(loadedGround.Get<MeshRendererComponent>()->meshUuid == 0xAABBCC);
}

TEST_CASE("层级序列化：parent UUID 正确解析", "[scene][serialization]") {
    World w;
    Entity root = w.CreateEntity("Root");
    Entity child = w.CreateEntity("Child");
    Entity grand = w.CreateEntity("Grand");

    w.SetParent(child, root);
    w.SetParent(grand, child);

    nlohmann::json j;
    auto wr = stringra::scene::WorldToJSON(w, j); REQUIRE(wr.ok());

    World loaded;
    auto result = stringra::scene::WorldFromJSON(j, loaded);
    REQUIRE(result.ok());

    Entity loadRoot  = loaded.FindByUUID(root.uuid);
    Entity loadChild = loaded.FindByUUID(child.uuid);
    Entity loadGrand = loaded.FindByUUID(grand.uuid);
    REQUIRE(loadRoot.IsValid());
    REQUIRE(loadChild.IsValid());
    REQUIRE(loadGrand.IsValid());

    // 层级正确
    REQUIRE(loaded.GetParent(loadRoot).handle == entt::entity(entt::null));
    REQUIRE(loaded.GetParent(loadChild).handle == loadRoot.handle);
    REQUIRE(loaded.GetParent(loadGrand).handle == loadChild.handle);
    REQUIRE(loaded.ChildCount(loadRoot) == 1);
    REQUIRE(loaded.ChildCount(loadChild) == 1);
    REQUIRE(loaded.ChildCount(loadGrand) == 0);
}

TEST_CASE("SaveScene / LoadScene 文件级往返", "[scene][serialization]") {
    World w;
    Entity e = w.CreateEntity("File Test");
    e.Add<PointLightComponent>().range = 42.0f;

    std::filesystem::path tmp = std::filesystem::temp_directory_path() / "stringra_scene_test_XXXXXX.stringra_scene.json";
    auto result = stringra::scene::SaveScene(w, tmp.string());
    REQUIRE(result.ok());
    REQUIRE(std::filesystem::exists(tmp));

    World loaded;
    auto r2 = stringra::scene::LoadScene(loaded, tmp.string());
    REQUIRE(r2.ok());
    REQUIRE(loaded.EntityCount() == 1);
    REQUIRE(loaded.FindByUUID(e.uuid).IsValid());
    REQUIRE_THAT(loaded.FindByUUID(e.uuid).Get<PointLightComponent>()->range, WithinAbs(42.0f, 1e-5f));

    std::filesystem::remove(tmp);
}

TEST_CASE("TransformComponent::LocalMatrix 是 T*R*S", "[scene][components]") {
    TransformComponent tc;
    tc.position = glm::vec3(10.0f, 0.0f, 0.0f);
    tc.rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);  // 无旋转
    tc.scale    = glm::vec3(2.0f, 2.0f, 2.0f);

    glm::mat4 m = tc.LocalMatrix();

    // 平移部分：最后一列应该是 (10, 0, 0, 1)
    REQUIRE_THAT(m[3][0], WithinAbs(10.0f, 1e-5f));
    REQUIRE_THAT(m[3][1], WithinAbs(0.0f, 1e-5f));
    REQUIRE_THAT(m[3][2], WithinAbs(0.0f, 1e-5f));
    REQUIRE_THAT(m[3][3], WithinAbs(1.0f, 1e-5f));

    // 缩放部分：对角线左上 2x2 应该是 2.0
    REQUIRE_THAT(m[0][0], WithinAbs(2.0f, 1e-5f));
    REQUIRE_THAT(m[1][1], WithinAbs(2.0f, 1e-5f));
}
