// M9 网络层验收测试：1 server + 2 client 同步、断线重连、版本拒绝、
// 200ms 延迟 + 5% 丢包，以及协议序列化。

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include "stringra/net/NetworkRuntime.h"
#include "stringra/net/NetProtocol.h"
#include "stringra/net/NetSerializer.h"
#include "stringra/net/NetTransport.h"
#include "stringra/scene/World.h"
#include "stringra/scene/components/TransformComponent.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <string>
#include <thread>
#include <vector>

namespace {

using namespace std::chrono_literals;

// 选择不与其它测试冲突的端口；StartServer 失败时调用方会重试。
std::uint16_t PickPort() {
    static std::atomic<std::uint32_t> sequence{0};
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    const auto base = static_cast<std::uint32_t>(
        std::chrono::duration_cast<std::chrono::microseconds>(now).count());
    return static_cast<std::uint16_t>(30000u + ((base + sequence++) % 20000u));
}

bool StartServerOnFreePort(stringra::net::NetworkRuntime& runtime, stringra::scene::World& world,
                           stringra::net::NetworkConfig& config) {
    for (int attempt = 0; attempt < 40; ++attempt) {
        config.port = PickPort();
        if (runtime.StartServer(world, config)) return true;
    }
    return false;
}

bool TickUntil(const std::function<void()>& tick, const std::function<bool()>& done,
               int timeoutMs) {
    const auto started = std::chrono::steady_clock::now();
    while (std::chrono::duration_cast<std::chrono::milliseconds>(
               std::chrono::steady_clock::now() - started)
               .count() < timeoutMs) {
        tick();
        if (done()) return true;
        std::this_thread::sleep_for(5ms);
    }
    tick();
    return done();
}

stringra::net::NetworkConfig MakeConfig(std::uint16_t port) {
    stringra::net::NetworkConfig config;
    config.address             = "127.0.0.1";
    config.port                = port;
    config.heartbeatIntervalMs = 100;
    config.timeoutMs           = 2000;
    config.reconnectDelayMs    = 200;
    config.snapshotIntervalMs  = 10;
    config.autoReconnect       = true;
    return config;
}

} // namespace

TEST_CASE("Net: protocol serializer round-trip", "[net]") {
    stringra::net::NetWriter writer;
    const std::string payload = "hello-net";
    stringra::net::WriteCustomMessage(writer, 0x1122334455667788ull, 42,
                                payload.data(), static_cast<std::uint32_t>(payload.size()));

    stringra::net::NetReader reader(writer.Data().data(), writer.Size());
    stringra::net::NetMessageId id{};
    REQUIRE(stringra::net::BeginRead(reader, id));
    CHECK(id == stringra::net::NetMessageId::Custom);

    std::uint64_t target = 0;
    std::uint16_t messageId = 0;
    std::vector<std::uint8_t> data;
    REQUIRE(stringra::net::ReadCustomMessage(reader, target, messageId, data));
    CHECK(target == 0x1122334455667788ull);
    CHECK(messageId == 42);
    CHECK(std::string(data.begin(), data.end()) == payload);
    CHECK(reader.Ok());
}

TEST_CASE("Net: one server replicates transforms to two clients", "[net]") {
    stringra::scene::World serverWorld;
    stringra::scene::World clientWorldA;
    stringra::scene::World clientWorldB;
    stringra::net::NetworkRuntime server;
    stringra::net::NetworkRuntime clientA;
    stringra::net::NetworkRuntime clientB;

    stringra::net::NetworkConfig serverConfig = MakeConfig(0);
    REQUIRE(StartServerOnFreePort(server, serverWorld, serverConfig));

    const stringra::net::NetworkConfig clientConfig = MakeConfig(serverConfig.port);
    REQUIRE(clientA.StartClient(clientWorldA, clientConfig));
    REQUIRE(clientB.StartClient(clientWorldB, clientConfig));

    auto tick = [&] {
        server.Tick(0.005f);
        clientA.Tick(0.005f);
        clientB.Tick(0.005f);
        serverWorld.ApplyPending();
        clientWorldA.ApplyPending();
        clientWorldB.ApplyPending();
    };

    REQUIRE(TickUntil(tick, [&] { return clientA.IsConnected() && clientB.IsConnected(); },
                      8000));
    CHECK(server.Status().clientCount == 2);
    CHECK(server.Status().role == stringra::net::NetworkRole::Server);
    CHECK(clientA.Status().role == stringra::net::NetworkRole::Client);
    CHECK(clientA.Status().protocolVersion == stringra::net::kProtocolVersion);

    // 服务端创建实体并移动 → 两个客户端均应出现并按 UUID 同步 Transform。
    auto box = serverWorld.CreateEntity("SyncBox");
    box.Add<stringra::scene::TransformComponent>();
    box.Get<stringra::scene::TransformComponent>()->position = {1.0f, 2.0f, 3.0f};
    const stringra::EntityId boxId = box.uuid;

    const auto replicated = [&] {
        return clientWorldA.FindByUUID(boxId).IsValid() &&
               clientWorldB.FindByUUID(boxId).IsValid();
    };
    REQUIRE(TickUntil(tick, replicated, 3000));

    const auto positionOf = [](stringra::scene::World& world, stringra::EntityId id) {
        auto entity = world.FindByUUID(id);
        const auto* transform = entity.Get<stringra::scene::TransformComponent>();
        return transform != nullptr ? transform->position : glm::vec3(0.0f);
    };
    CHECK(positionOf(clientWorldA, boxId).x == Catch::Approx(1.0f).margin(1e-4));
    CHECK(positionOf(clientWorldA, boxId).y == Catch::Approx(2.0f).margin(1e-4));
    CHECK(positionOf(clientWorldB, boxId).z == Catch::Approx(3.0f).margin(1e-4));

    box.Get<stringra::scene::TransformComponent>()->position = {7.5f, -1.0f, 0.25f};
    REQUIRE(TickUntil(tick, [&] {
                return positionOf(clientWorldA, boxId).x ==
                       Catch::Approx(7.5f).margin(1e-4);
            },
            3000));
    CHECK(positionOf(clientWorldB, boxId).x == Catch::Approx(7.5f).margin(1e-4));

    CHECK(server.Status().snapshotsSent > 0);
    CHECK(clientA.Status().snapshotsReceived > 0);
}

TEST_CASE("Net: reconnect after server restarts", "[net]") {
    stringra::scene::World serverWorld;
    stringra::scene::World clientWorld;
    stringra::net::NetworkRuntime server;
    stringra::net::NetworkRuntime client;

    stringra::net::NetworkConfig serverConfig = MakeConfig(0);
    serverConfig.timeoutMs = 600;
    REQUIRE(StartServerOnFreePort(server, serverWorld, serverConfig));

    stringra::net::NetworkConfig clientConfig = MakeConfig(serverConfig.port);
    clientConfig.timeoutMs = 600;
    REQUIRE(client.StartClient(clientWorld, clientConfig));

    auto tick = [&] {
        server.Tick(0.005f);
        client.Tick(0.005f);
        serverWorld.ApplyPending();
        clientWorld.ApplyPending();
    };

    REQUIRE(TickUntil(tick, [&] { return client.IsConnected(); }, 8000));

    // 服务端下线：客户端应超时并进入断开状态。
    server.Stop();
    REQUIRE(TickUntil(tick, [&] { return !client.IsConnected(); }, 5000));

    // 同一端口重新启动服务端，客户端自动重连。
    REQUIRE(server.StartServer(serverWorld, serverConfig));
    REQUIRE(TickUntil(tick, [&] { return client.IsConnected(); }, 8000));
    CHECK(client.Status().reconnectCount >= 1);
    CHECK(server.Status().clientCount == 1);

    auto sphere = serverWorld.CreateEntity("ReplicatedAfterReconnect");
    sphere.Add<stringra::scene::TransformComponent>();
    sphere.Get<stringra::scene::TransformComponent>()->position = {4.0f, 5.0f, 6.0f};
    const stringra::EntityId sphereId = sphere.uuid;
    REQUIRE(TickUntil(tick, [&] { return clientWorld.FindByUUID(sphereId).IsValid(); }, 3000));

    const auto* transform =
        clientWorld.FindByUUID(sphereId).Get<stringra::scene::TransformComponent>();
    REQUIRE(transform != nullptr);
    CHECK(transform->position.y == Catch::Approx(5.0f).margin(1e-4));
}

TEST_CASE("Net: protocol version mismatch is rejected", "[net]") {
    stringra::scene::World serverWorld;
    stringra::scene::World clientWorld;
    stringra::net::NetworkRuntime server;
    stringra::net::NetworkRuntime client;

    stringra::net::NetworkConfig serverConfig = MakeConfig(0);
    serverConfig.protocolVersion = 1;
    REQUIRE(StartServerOnFreePort(server, serverWorld, serverConfig));

    stringra::net::NetworkConfig clientConfig = MakeConfig(serverConfig.port);
    clientConfig.protocolVersion = 2;
    REQUIRE(client.StartClient(clientWorld, clientConfig));

    auto tick = [&] {
        server.Tick(0.005f);
        client.Tick(0.005f);
        serverWorld.ApplyPending();
        clientWorld.ApplyPending();
    };

    REQUIRE(TickUntil(tick, [&] {
        return client.Status().clientState == stringra::net::ClientConnectionState::Failed;
    }, 5000));

    CHECK_FALSE(client.IsConnected());
    CHECK(client.LastError().find("protocol") != std::string::npos);
    CHECK(server.Status().clientCount == 0);

    // 版本错误是致命错误：失败后不应反复重连。
    const std::uint64_t reconnects = client.Status().reconnectCount;
    for (int i = 0; i < 100; ++i) tick();
    CHECK(client.Status().reconnectCount == reconnects);
    CHECK(client.Status().clientState == stringra::net::ClientConnectionState::Failed);
}

TEST_CASE("Net: runs with 200ms latency and 5% packet loss", "[net]") {
    stringra::scene::World serverWorld;
    stringra::scene::World clientWorld;
    stringra::net::NetworkRuntime server;
    stringra::net::NetworkRuntime client;

    stringra::net::NetSimulation simulation;
    simulation.latencyMs = 200;
    simulation.packetLoss = 0.05f;

    stringra::net::NetworkConfig serverConfig = MakeConfig(0);
    serverConfig.timeoutMs = 4000;
    serverConfig.simulation = simulation;
    REQUIRE(StartServerOnFreePort(server, serverWorld, serverConfig));

    stringra::net::NetworkConfig clientConfig = MakeConfig(serverConfig.port);
    clientConfig.timeoutMs = 4000;
    clientConfig.simulation = simulation;
    REQUIRE(client.StartClient(clientWorld, clientConfig));

    auto tick = [&] {
        server.Tick(0.005f);
        client.Tick(0.005f);
        serverWorld.ApplyPending();
        clientWorld.ApplyPending();
    };

    // 单向 200ms：一次 Hello/Welcome 往返约 400ms；可靠消息丢失由 ENet 重传。
    REQUIRE(TickUntil(tick, [&] { return client.IsConnected(); }, 10000));
    CHECK(client.Status().simulation.latencyMs == 200);
    CHECK(client.Status().simulation.packetLoss == Catch::Approx(0.05f));

    auto cube = serverWorld.CreateEntity("LaggyCube");
    cube.Add<stringra::scene::TransformComponent>();
    cube.Get<stringra::scene::TransformComponent>()->position = {2.0f, 0.0f, -3.0f};
    const stringra::EntityId cubeId = cube.uuid;

    REQUIRE(TickUntil(tick, [&] { return clientWorld.FindByUUID(cubeId).IsValid(); }, 5000));

    cube.Get<stringra::scene::TransformComponent>()->position = {10.0f, 1.0f, 1.0f};
    REQUIRE(TickUntil(tick, [&] {
                const auto* transform =
                    clientWorld.FindByUUID(cubeId).Get<stringra::scene::TransformComponent>();
                return transform != nullptr &&
                       transform->position.x == Catch::Approx(10.0f).margin(1e-4);
            },
            6000));

    // 快照按 100Hz 持续发送，5% 丢包下应出现被丢弃的应用层消息。
    CHECK(server.Status().snapshotsSent > 0);
    CHECK(client.Status().snapshotsReceived > 0);
    CHECK(server.Status().simulatedDrops + client.Status().simulatedDrops > 0);
}
