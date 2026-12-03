#pragma once

// M9 传输层抽象（INetTransport）。MVP 使用 ENet；后续可替换 GameNetworkingSockets。
// 上层（NetworkRuntime）只依赖本接口，不直接包含 ENet 头。

#include "stringra/core/Result.h"
#include "stringra/net/NetTypes.h"

#include <cstddef>
#include <cstdint>
#include <memory>

namespace stringra::net {

class INetTransport {
public:
    virtual ~INetTransport() = default;

    // 监听端口（服务端）。maxPeers 为最大连接数。
    virtual stringra::Result<void> Listen(const NetAddress& address, int maxPeers) = 0;

    // 连接服务端；返回对端句柄（连接事件随后由 Poll 投递）。
    virtual stringra::Result<NetPeerId> Connect(const NetAddress& address, int channelCount) = 0;

    virtual void Disconnect(NetPeerId peer) = 0;

    // 处理 ENet 事件并投递到事件队列；timeoutMs 为最长等待时间。
    virtual void Poll(std::uint32_t timeoutMs) = 0;

    virtual stringra::Result<void> Send(NetPeerId peer, const void* data, std::size_t size,
                                  bool reliable) = 0;

    // 取出一个事件；没有事件返回 false。
    virtual bool NextEvent(NetEvent& out) = 0;

    [[nodiscard]] virtual NetStats GetStats(NetPeerId peer) const = 0;
    virtual void SetSimulation(const NetSimulation& simulation) = 0;
    [[nodiscard]] virtual NetSimulation GetSimulation() const = 0;

    [[nodiscard]] virtual std::size_t PeerCount() const = 0;
    [[nodiscard]] virtual std::uint16_t LocalPort() const = 0;
};

// ENet 实现。每个实例独占一个 ENetHost；可监听、可连接、可同时多对端。
[[nodiscard]] std::unique_ptr<INetTransport> CreateENetTransport();

} // namespace stringra::net
