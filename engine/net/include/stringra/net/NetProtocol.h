#pragma once

// M9 协议：消息 ID、握手/心跳/快照结构、版本常量。
// 所有结构均为 POD；线上编码统一使用 NetWriter/NetReader。

#include "stringra/net/NetSerializer.h"
#include "stringra/net/NetTypes.h"

#include <cstdint>
#include <string>
#include <vector>

namespace stringra::net {

// 协议版本：客户端与服务端不一致时拒绝连接（AC：版本不匹配拒绝）。
inline constexpr std::uint32_t kProtocolVersion = 1u;

// 通道约定：0 = 可靠（握手/心跳/自定义消息），1 = 不可靠（Transform 快照）。
inline constexpr std::uint8_t kChannelReliable   = 0;
inline constexpr std::uint8_t kChannelUnreliable = 1;

inline constexpr std::uint32_t kDefaultPort        = 7777u;
inline constexpr std::uint32_t kMaxClientNameBytes = 63u;

enum class NetMessageId : std::uint16_t {
    Hello        = 1,
    Welcome      = 2,
    Reject       = 3,
    Heartbeat    = 4,
    HeartbeatAck = 5,
    Snapshot     = 10,
    EntityDestroy = 11,
    Custom       = 100,  // 逻辑模块消息起点
};

enum class NetRejectReason : std::uint8_t {
    ProtocolVersion = 1,
    ServerFull      = 2,
    HandshakeTimeout = 3,
    ShuttingDown    = 4,
};

inline constexpr std::uint8_t kSnapshotFlagSpawn = 0x01u;

struct NetHello {
    std::uint32_t protocolVersion = kProtocolVersion;
    std::uint64_t clientNonce = 0;
    char          name[64] = {};
};

struct NetWelcome {
    std::uint32_t protocolVersion = kProtocolVersion;
    std::uint64_t sessionId = 0;
};

struct NetReject {
    std::uint8_t reason = 0;
    char         message[96] = {};
};

struct NetHeartbeat {
    std::uint64_t clientTimeMs = 0;
};

struct NetHeartbeatAck {
    std::uint64_t clientTimeMs = 0;
};

// 固定部分；spawn 时其后追加名称字符串。
struct NetTransformSnapshot {
    std::uint64_t uuid = 0;
    float         position[3] = {};
    float         rotation[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    float         scale[3] = {1.0f, 1.0f, 1.0f};
    std::uint8_t  flags = 0;
};

struct NetEntityDestroy {
    std::uint64_t uuid = 0;
};

// 自定义消息：目标实体 + 模块消息 ID + 原始字节。
inline std::vector<std::uint8_t> EncodeMessage(NetMessageId id) {
    NetWriter writer;
    writer.WriteU16(static_cast<std::uint16_t>(id));
    return writer.Take();
}

inline void BeginMessage(NetWriter& writer, NetMessageId id) {
    writer.WriteU16(static_cast<std::uint16_t>(id));
}

inline bool BeginRead(NetReader& reader, NetMessageId& outId) {
    const std::uint16_t raw = reader.ReadU16();
    if (!reader.Ok()) return false;
    outId = static_cast<NetMessageId>(raw);
    return true;
}

inline void WriteCustomMessage(NetWriter& writer, std::uint64_t target,
                               std::uint16_t messageId, const void* data,
                               std::uint32_t size) {
    BeginMessage(writer, NetMessageId::Custom);
    writer.WriteU64(target);
    writer.WriteU16(messageId);
    writer.WriteU32(size);
    writer.WriteBytes(data, size);
}

inline bool ReadCustomMessage(NetReader& reader, std::uint64_t& outTarget,
                              std::uint16_t& outMessageId,
                              std::vector<std::uint8_t>& outData) {
    outTarget = reader.ReadU64();
    outMessageId = reader.ReadU16();
    const std::uint32_t size = reader.ReadU32();
    if (!reader.Ok()) return false;
    outData.resize(size);
    return reader.ReadBytes(outData.data(), size);
}

} // namespace stringra::net
