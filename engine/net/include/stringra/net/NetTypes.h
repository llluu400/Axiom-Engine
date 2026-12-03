#pragma once

// 网络基础类型（M9）。跨模块/跨 ABI 只使用 POD；字符串仅在协议内部使用。

#include <cstdint>
#include <string>
#include <vector>

namespace stringra::net {

// 对端句柄：0 表示无效。由传输层分配，仅在单个传输实例内有效。
using NetPeerId = std::uint32_t;
inline constexpr NetPeerId kInvalidPeerId = 0;

struct NetAddress {
    std::string   host;
    std::uint16_t port = 0;
};

// 测试/调试用的网络模拟参数。
struct NetSimulation {
    std::uint32_t latencyMs  = 0;     // 单向延迟，作用在应用层收发包上
    float         packetLoss = 0.0f;  // [0,1]，仅模拟应用层消息丢失
};

// 传输层统计（单对端；服务端由运行时聚合）。
struct NetStats {
    std::uint32_t rttMs              = 0;
    float         packetLossPercent  = 0.0f;
    std::uint64_t packetsSent        = 0;
    std::uint64_t packetsLost        = 0;
    std::uint64_t messagesSent       = 0;
    std::uint64_t messagesReceived   = 0;
    std::uint64_t bytesSent          = 0;
    std::uint64_t bytesReceived      = 0;
    std::uint64_t simulatedDrops     = 0;
};

enum class NetEventType : std::uint8_t {
    Connected    = 0,
    Disconnected = 1,
    Received     = 2,
};

struct NetEvent {
    NetEventType              type = NetEventType::Received;
    NetPeerId                 peer = kInvalidPeerId;
    std::vector<std::uint8_t> data;
};

} // namespace stringra::net
