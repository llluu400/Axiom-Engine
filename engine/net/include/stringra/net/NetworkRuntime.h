#pragma once

// M9 网络运行时：连接握手 / 心跳 / 超时 / 重连、协议版本校验、
// 权威服务器 Transform 复制，以及逻辑模块宿主 API 的消息通道。
// 上层只依赖本接口，不直接接触 ENet。

#include "stringra/net/NetProtocol.h"
#include "stringra/net/NetTypes.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace stringra::scene {
class World;
}

namespace stringra::net {

class INetTransport;

enum class NetworkRole : std::uint8_t {
    Offline = 0,
    Server  = 1,
    Client  = 2,
};

enum class ClientConnectionState : std::uint8_t {
    Disconnected = 0,
    Connecting   = 1,
    Handshaking  = 2,
    Connected    = 3,
    Failed       = 4,
};

struct NetworkConfig {
    std::uint16_t port                = static_cast<std::uint16_t>(kDefaultPort);
    std::string   address             = "127.0.0.1";
    std::uint32_t protocolVersion     = kProtocolVersion;
    std::uint32_t maxClients          = 8;
    std::uint32_t heartbeatIntervalMs = 500;
    std::uint32_t timeoutMs           = 4000;
    std::uint32_t reconnectDelayMs    = 1000;
    std::uint32_t snapshotIntervalMs  = 50;
    bool          autoReconnect       = true;
    bool          reliableSnapshots   = false;
    std::string   clientName          = "Client";
    NetSimulation simulation{};
};

// Network 面板直接消费的快照（全部 POD/值类型）。
struct NetworkStatus {
    NetworkRole          role = NetworkRole::Offline;
    ClientConnectionState clientState = ClientConnectionState::Disconnected;
    bool                 listening = false;
    std::uint16_t        port = 0;
    std::string          address;
    std::uint32_t        protocolVersion = kProtocolVersion;
    std::uint32_t        rttMs = 0;
    float                packetLossPercent = 0.0f;
    std::uint64_t        messagesSent = 0;
    std::uint64_t        messagesReceived = 0;
    std::uint64_t        bytesSent = 0;
    std::uint64_t        bytesReceived = 0;
    std::uint64_t        snapshotsSent = 0;
    std::uint64_t        snapshotsReceived = 0;
    std::uint64_t        simulatedDrops = 0;
    std::uint32_t        clientCount = 0;
    std::uint64_t        reconnectCount = 0;
    std::string          lastError;
    NetSimulation        simulation{};
};

struct NetworkClientInfo {
    NetPeerId     peer = kInvalidPeerId;
    std::uint32_t rttMs = 0;
    float         packetLossPercent = 0.0f;
    std::uint64_t messagesSent = 0;
    std::uint64_t messagesReceived = 0;
};

// 单个逻辑模块实例的消息（由宿主 API 取走）。
struct NetworkCustomMessage {
    std::uint16_t             messageId = 0;
    std::vector<std::uint8_t> data;
};

class NetworkRuntime {
public:
    NetworkRuntime();
    ~NetworkRuntime();

    NetworkRuntime(const NetworkRuntime&) = delete;
    NetworkRuntime& operator=(const NetworkRuntime&) = delete;

    // 服务端：监听并复制 world 中的 Transform（权威服务器）。
    bool StartServer(stringra::scene::World& world, const NetworkConfig& config = {});
    // 客户端：连接服务端；收到的快照写入 world。
    bool StartClient(stringra::scene::World& world, const NetworkConfig& config = {});

    void Stop();

    // 每帧调用（deltaSeconds 仅用于日志/后续扩展，网络推进按真实时间）。
    void Tick(float deltaSeconds);

    [[nodiscard]] NetworkRole Role() const;
    [[nodiscard]] bool IsRunning() const;
    [[nodiscard]] bool IsConnected() const;
    [[nodiscard]] NetworkStatus Status() const;
    [[nodiscard]] std::vector<NetworkClientInfo> Clients() const;
    [[nodiscard]] const std::string& LastError() const;

    void SetSimulation(const NetSimulation& simulation);
    [[nodiscard]] NetSimulation Simulation() const;

    // ---- 逻辑模块宿主 API ------------------------------------------------
    // 客户端：发往服务器；服务端：广播给所有已完成握手的客户端。
    // entity 为消息目标实体 UUID（通常就是发送者实例的实体）。
    // 返回 0 成功，<0 失败。
    int SendCustom(std::uint64_t entity, std::uint16_t messageId, const void* data,
                   std::uint32_t size);

    // 取出目标实体的一条消息。返回消息字节数；0 表示没有消息。
    // capacity 不足时不弹出消息，返回所需字节数。
    std::uint32_t ReceiveCustom(std::uint64_t entity, std::uint16_t* outMessageId,
                                void* buffer, std::uint32_t capacity);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace stringra::net
