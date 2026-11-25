#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "ax/logic/LogicSystem.h"
#include "ax/logic/ModuleHost.h"
#include "ax/scene/World.h"
#include "ax/scene/components/LogicModuleComponent.h"
#include "ax/scene/components/TransformComponent.h"

#include <string>

namespace {

ax::scene::Entity AddLogicEntity(ax::scene::World& world, const std::string& moduleName) {
    auto entity = world.CreateEntity("Logic");
    entity.Add<ax::scene::TransformComponent>();
    ax::scene::LogicModuleComponent component;
    component.moduleName = moduleName;
    entity.Add<ax::scene::LogicModuleComponent>() = component;
    return entity;
}

} // namespace

TEST_CASE("Logic: module host validates ABI and descriptor", "[logic]") {
    auto loaded = ax::logic::ModuleHost::Load(AX_TEST_MODULE_PATH);
    REQUIRE(loaded.ok());
    auto& module = loaded.value();
    REQUIRE(module->IsValid());
    CHECK(module->Name() == "test_game_module");
    CHECK(module->Path() == AX_TEST_MODULE_PATH);

    auto bad = ax::logic::ModuleHost::Load(AX_TEST_BAD_MODULE_PATH);
    REQUIRE_FALSE(bad.ok());
    CHECK(bad.error().code == ax::ErrorCode::ModuleLoadError);
    CHECK(bad.error().message.find("ABI version") != std::string::npos);
}

TEST_CASE("Logic: instance lifecycle, host transform API and hot reload", "[logic]") {
    ax::scene::World world;
    auto entity = AddLogicEntity(world, "test_game_module");
    auto transform = entity.Get<ax::scene::TransformComponent>();
    REQUIRE(transform != nullptr);

    ax::logic::LogicSystem logic(world, "");
    auto load = logic.LoadModule("test_game_module", AX_TEST_MODULE_PATH);
    REQUIRE(load.ok());
    CHECK(logic.ModuleCount() == 1);

    auto created = logic.CreateInstances();
    REQUIRE(created.ok());
    CHECK(logic.InstanceCount() == 1);

    logic.Update(1.0f / 60.0f);
    CHECK(transform->position.x == Catch::Approx(1.0f).margin(0.001f));
    logic.Update(1.0f / 60.0f);
    CHECK(transform->position.x == Catch::Approx(2.0f).margin(0.001f));

    for (int i = 0; i < 20; ++i) {
        auto reload = logic.ReloadModule("test_game_module", AX_TEST_MODULE_PATH);
        REQUIRE(reload.ok());
        REQUIRE(logic.InstanceCount() == 1);
    }

    logic.Update(1.0f / 60.0f);
    CHECK(transform->position.x == Catch::Approx(3.0f).margin(0.001f));

    logic.DestroyInstances();
    CHECK(logic.InstanceCount() == 0);
}

TEST_CASE("Logic: missing module skips entity without failing startup", "[logic]") {
    ax::scene::World world;
    AddLogicEntity(world, "module_that_does_not_exist");

    ax::logic::LogicSystem logic(world, "");
    auto created = logic.CreateInstances();
    REQUIRE(created.ok());
    CHECK(logic.InstanceCount() == 0);
    CHECK(logic.ModuleCount() == 0);
}

TEST_CASE("Logic: repeated start/stop destroys every instance", "[logic]") {
    for (int iteration = 0; iteration < 20; ++iteration) {
        ax::scene::World world;
        AddLogicEntity(world, "test_game_module");

        ax::logic::LogicSystem logic(world, "");
        auto load = logic.LoadModule("test_game_module", AX_TEST_MODULE_PATH);
        REQUIRE(load.ok());
        auto created = logic.CreateInstances();
        REQUIRE(created.ok());
        REQUIRE(logic.InstanceCount() == 1);
        logic.Update(1.0f / 60.0f);
        logic.DestroyInstances();
        CHECK(logic.InstanceCount() == 0);
    }
}
