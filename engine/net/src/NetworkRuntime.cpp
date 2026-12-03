#include "stringra/net/NetworkRuntime.h"

#include "stringra/core/Log.h"
#include "stringra/net/NetTransport.h"
#include "stringra/scene/World.h"
#include "stringra/scene/components/Hierarchy.h"
#include "stringra/scene/components/TransformComponent.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <deque>
#include <random>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace stringra::net {

namespace {

std::uint64_t NowMs() {
    using namespace std::chrono;
    return static_cast<std::uint64_t>(
        duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

std::uint64_t MakeNonce() {
    static std::mt19937_64 rng(std::random_device{}());
    return rng();
}

const char* RejectReasonText(NetRejectReason reason) {
    switch (reason) {
    case NetRejectReason::ProtocolVersion:  return "protocol version mismatch";
    case NetRejectReason::ServerFull:       return "server full";
    case NetRejectReason::HandshakeTimeout: return "handshake timeout";
    case NetRejectReason::ShuttingDown:     return "server shutting down";
    }
    return "connection rejected";
}

} // namespace

struct NetworkRuntime::Impl {
    struct ClientSession {
        NetPeerId                  peer = kInvalidPeerId;
        std::uint64_t              sessionId = 0;
        bool                       handshakeDone = false;
        std::uint64_t              lastReceiveMs = 0;
        std::string                name;
        std::unordered_set<std::uint64_t> knownEntities;
    };

    struct ReplicationEntry {
        std::uint64_t uuid = 0;
        std::string   name;
        float         position[3] = {};
        float         rotation[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        float         scale[3] = {1.0f, 1.0f, 1.0f};
    };

    NetworkRole                      role = NetworkRole::Offline;
    NetworkConfig                    config;
    stringra::scene::World*                world = nullptr;
    std::unique_ptr<INetTransport>   transport;
    std::string                      lastError;

    // 客户端状态
    ClientConnectionState clientState = ClientConnectionState::Disconnected;
    NetPeerId             serverPeer = kInvalidPeerId;
    std::uint64_t         lastHeartbeatMs = 0;
    std::uint64_t         lastAckMs = 0;
    std::uint64_t         nextReconnectMs = 0;
    std::uint64_t         reconnectCount = 0;
    bool                  fatalError = false;

    // 服务端状态
    std::unordered_map<NetPeerId, ClientSession> clients;
    std::uint64_t nextSessionId = 1;

    struct PendingClose {
        NetPeerId     peer = kInvalidPeerId;
        std::uint64_t closeAtMs = 0;
    };
    std::vector<PendingClose> pendingClose;

    // 复制
    std::uint64_t lastSnapshotMs = 0;
    std::uint64_t snapshotsSent = 0;
    std::uint64_t snapshotsReceived = 0;

    // 逻辑模块消息：目标实体 UUID → 消息队列
    std::unordered_map<std::uint64_t, std::deque<NetworkCustomMessage>> customQueue;

    // -----------------------------------------------------------------------
    // 生命周期
    // -----------------------------------------------------------------------
    void Stop() {
        if (transport != nullptr) {
            if (role == NetworkRole::Server) {
                for (const auto& [peer, session] : clients) {
                    (void)session;
                    transport->Disconnect(peer);
                }
            } else if (serverPeer != kInvalidPeerId) {
                transport->Disconnect(serverPeer);
            }
            transport.reset();
        }
        role = NetworkRole::Offline;
        world = nullptr;
        clients.clear();
        pendingClose.clear();
        customQueue.clear();
        clientState = ClientConnectionState::Disconnected;
        serverPeer = kInvalidPeerId;
        lastHeartbeatMs = 0;
        lastAckMs = 0;
        nextReconnectMs = 0;
        fatalError = false;
        lastSnapshotMs = 0;
        snapshotsSent = 0;
        snapshotsReceived = 0;
    }

    bool StartServer(stringra::scene::World& targetWorld, const NetworkConfig& cfg) {
        Stop();
        world = &targetWorld;
        config = cfg;
        role = NetworkRole::Server;

        transport = CreateENetTransport();
        if (transport == nullptr) {
            lastError = "cannot create ENet transport";
            role = NetworkRole::Offline;
            return false;
        }
        transport->SetSimulation(config.simulation);

        NetAddress bindAddress;
        bindAddress.host = config.address.empty() ? "0.0.0.0" : config.address;
        bindAddress.port = config.port;
        const auto listenResult = transport->Listen(bindAddress, static_cast<int>(config.maxClients));
        if (!listenResult.ok()) {
            lastError = listenResult.error().message;
            transport.reset();
            role = NetworkRole::Offline;
            return false;
        }
        config.port = transport->LocalPort();
        lastSnapshotMs = NowMs();
        lastError.clear();
        STRINGRA_LOG_INFO("net", "server started on port {}", config.port);
        return true;
    }

    bool StartClient(stringra::scene::World& targetWorld, const NetworkConfig& cfg) {
        Stop();
        world = &targetWorld;
        config = cfg;
        role = NetworkRole::Client;

        transport = CreateENetTransport();
        if (transport == nullptr) {
            lastError = "cannot create ENet transport";
            role = NetworkRole::Offline;
            return false;
        }
        transport->SetSimulation(config.simulation);

        NetAddress serverAddress;
        serverAddress.host = config.address;
        serverAddress.port = config.port;
        const auto connectResult = transport->Connect(serverAddress, 2);
        if (!connectResult.ok()) {
            lastError = connectResult.error().message;
            transport.reset();
            role = NetworkRole::Offline;
            return false;
        }
        serverPeer = connectResult.value();
        clientState = ClientConnectionState::Connecting;
        lastHeartbeatMs = NowMs();
        lastAckMs = lastHeartbeatMs;
        nextReconnectMs = 0;
        reconnectCount = 0;
        fatalError = false;
        lastError.clear();
        STRINGRA_LOG_INFO("net", "client connecting to {}:{}", cfg.address, cfg.port);
        return true;
    }

    // -----------------------------------------------------------------------
    // 事件处理
    // -----------------------------------------------------------------------
    bool Send(NetPeerId peer, const NetWriter& writer, bool reliable) {
        if (transport == nullptr || peer == kInvalidPeerId) return false;
        const auto result = transport->Send(peer, writer.Data().data(), writer.Size(), reliable);
        return result.ok();
    }

    void SendHello(NetPeerId peer) {
        NetWriter writer;
        BeginMessage(writer, NetMessageId::Hello);
        NetHello hello;
        hello.protocolVersion = config.protocolVersion;
        hello.clientNonce   = MakeNonce();
        std::snprintf(hello.name, sizeof(hello.name), "%s", config.clientName.c_str());
        writer.WriteU32(hello.protocolVersion);
        writer.WriteU64(hello.clientNonce);
        writer.WriteString(hello.name);
        Send(peer, writer, true);
        STRINGRA_LOG_DEBUG("net", "hello -> peer {} (protocol {})", peer, config.protocolVersion);
    }

    void SendReject(NetPeerId peer, NetRejectReason reason, const std::string& detail) {
        NetWriter writer;
        BeginMessage(writer, NetMessageId::Reject);
        writer.WriteU8(static_cast<std::uint8_t>(reason));
        std::string message = RejectReasonText(reason);
        if (!detail.empty()) message += ": " + detail;
        writer.WriteString(message);
        Send(peer, writer, true);
        pendingClose.push_back({peer, NowMs() + 250});
        STRINGRA_LOG_WARN("net", "reject peer {}: {}", peer, message);
    }

    void SendWelcome(NetPeerId peer, const ClientSession& session) {
        NetWriter writer;
        BeginMessage(writer, NetMessageId::Welcome);
        writer.WriteU32(config.protocolVersion);
        writer.WriteU64(session.sessionId);
        Send(peer, writer, true);
    }

    void HandleHello(NetPeerId peer, NetReader& reader) {
        const std::uint32_t version = reader.ReadU32();
        (void)reader.ReadU64();  // client nonce（当前仅用于日志/未来认证）
        std::string name;
        reader.ReadString(name);
        if (!reader.Ok()) {
            SendReject(peer, NetRejectReason::ProtocolVersion, "malformed hello");
            return;
        }
        if (version != config.protocolVersion) {
            SendReject(peer, NetRejectReason::ProtocolVersion,
                       "server " + std::to_string(config.protocolVersion) + ", client " +
                           std::to_string(version));
            return;
        }
        auto it = clients.find(peer);
        if (it == clients.end()) return;
        if (!it->second.handshakeDone &&
            clients.size() >= static_cast<std::size_t>(config.maxClients)) {
            SendReject(peer, NetRejectReason::ServerFull, {});
            return;
        }
        ClientSession& session = it->second;
        session.handshakeDone = true;
        session.sessionId = nextSessionId++;
        session.lastReceiveMs = NowMs();
        session.name = name;
        SendWelcome(peer, session);
        STRINGRA_LOG_INFO("net", "client {} ({}) accepted as session {}", peer, session.name,
                    session.sessionId);
    }

    void HandleSnapshot(NetReader& reader) {
        if (world == nullptr) return;
        const std::uint16_t count = reader.ReadU16();
        if (!reader.Ok()) return;

        bool reindex = false;
        for (std::uint16_t i = 0; i < count; ++i) {
            NetTransformSnapshot snapshot;
            snapshot.uuid = reader.ReadU64();
            for (float& value : snapshot.position) value = reader.ReadF32();
            for (float& value : snapshot.rotation) value = reader.ReadF32();
            for (float& value : snapshot.scale) value = reader.ReadF32();
            snapshot.flags = reader.ReadU8();
            std::string spawnName;
            if ((snapshot.flags & kSnapshotFlagSpawn) != 0) {
                reader.ReadString(spawnName);
            }
            if (!reader.Ok()) return;

            auto entity = world->FindByUUID(snapshot.uuid);
            if (!entity.IsValid()) {
                entity = world->CreateEntity(spawnName.empty() ? "NetEntity" : spawnName);
                if (auto* uuid = entity.Get<stringra::scene::UuidComponent>()) {
                    uuid->uuid = snapshot.uuid;
                }
                entity.uuid = snapshot.uuid;
                entity.Add<stringra::scene::TransformComponent>();
                reindex = true;
            } else if (!entity.Has<stringra::scene::TransformComponent>()) {
                entity.Add<stringra::scene::TransformComponent>();
            }
            if (auto* transform = entity.Get<stringra::scene::TransformComponent>()) {
                transform->position =
                    glm::vec3(snapshot.position[0], snapshot.position[1], snapshot.position[2]);
                transform->rotation =
                    glm::quat(snapshot.rotation[3], snapshot.rotation[0], snapshot.rotation[1],
                              snapshot.rotation[2]);
                transform->scale =
                    glm::vec3(snapshot.scale[0], snapshot.scale[1], snapshot.scale[2]);
            }
        }
        if (reindex) world->ReindexAllUUIDs();
        ++snapshotsReceived;
    }

    void HandleDestroy(NetReader& reader) {
        const std::uint64_t uuid = reader.ReadU64();
        if (!reader.Ok() || world == nullptr) return;
        auto entity = world->FindByUUID(uuid);
        if (entity.IsValid()) {
            world->DestroyEntity(entity);
            world->ApplyPending();
        }
    }

    void HandleCustom(NetReader& reader, NetPeerId /*peer*/) {
        std::uint64_t target = 0;
        std::uint16_t messageId = 0;
        std::vector<std::uint8_t> payload;
        if (!ReadCustomMessage(reader, target, messageId, payload)) return;
        NetworkCustomMessage message;
        message.messageId = messageId;
        message.data = std::move(payload);
        customQueue[target].push_back(std::move(message));
    }

    void HandleMessage(NetPeerId peer, const std::uint8_t* data, std::size_t size) {
        NetReader reader(data, size);
        NetMessageId id = NetMessageId::Custom;
        if (!BeginRead(reader, id)) return;

        switch (id) {
        case NetMessageId::Hello:
            if (role == NetworkRole::Server) HandleHello(peer, reader);
            break;
        case NetMessageId::Welcome: {
            if (role != NetworkRole::Client) break;
            const std::uint32_t version = reader.ReadU32();
            (void)reader.ReadU64();  // session id
            if (!reader.Ok()) break;
            if (version != config.protocolVersion) {
                lastError = "protocol version mismatch in welcome";
                clientState = ClientConnectionState::Failed;
                fatalError = true;
                transport->Disconnect(peer);
                break;
            }
            clientState = ClientConnectionState::Connected;
            lastAckMs = NowMs();
            STRINGRA_LOG_INFO("net", "handshake complete with server (peer {})", peer);
            break;
        }
        case NetMessageId::Reject: {
            if (role != NetworkRole::Client) break;
            const std::uint8_t reason = reader.ReadU8();
            std::string message;
            reader.ReadString(message);
            if (!reader.Ok()) message = RejectReasonText(static_cast<NetRejectReason>(reason));
            lastError = message.empty() ? RejectReasonText(static_cast<NetRejectReason>(reason))
                                        : message;
            clientState = ClientConnectionState::Failed;
            fatalError = true;
            STRINGRA_LOG_WARN("net", "server rejected connection: {}", lastError);
            transport->Disconnect(peer);
            break;
        }
        case NetMessageId::Heartbeat: {
            if (role != NetworkRole::Server) break;
            (void)reader.ReadU64();
            auto it = clients.find(peer);
            if (it != clients.end()) it->second.lastReceiveMs = NowMs();
            NetWriter writer;
            BeginMessage(writer, NetMessageId::HeartbeatAck);
            writer.WriteU64(NowMs());
            Send(peer, writer, true);
            break;
        }
        case NetMessageId::HeartbeatAck:
            if (role == NetworkRole::Client) {
                (void)reader.ReadU64();
                lastAckMs = NowMs();
            }
            break;
        case NetMessageId::Snapshot:
            if (role == NetworkRole::Client &&
                clientState == ClientConnectionState::Connected) {
                HandleSnapshot(reader);
            }
            break;
        case NetMessageId::EntityDestroy:
            if (role == NetworkRole::Client &&
                clientState == ClientConnectionState::Connected) {
                HandleDestroy(reader);
            }
            break;
        case NetMessageId::Custom:
            if (role == NetworkRole::Server) {
                auto it = clients.find(peer);
                if (it == clients.end() || !it->second.handshakeDone) break;
            }
            HandleCustom(reader, peer);
            break;
        default:
            STRINGRA_LOG_DEBUG("net", "ignore unknown message id {}", static_cast<int>(id));
            break;
        }
    }

    void ProcessEvents() {
        NetEvent event;
        while (transport != nullptr && transport->NextEvent(event)) {
            switch (event.type) {
            case NetEventType::Connected:
                if (role == NetworkRole::Client && event.peer == serverPeer) {
                    clientState = ClientConnectionState::Handshaking;
                    SendHello(event.peer);
                } else if (role == NetworkRole::Server) {
                    ClientSession session;
                    session.peer = event.peer;
                    session.lastReceiveMs = NowMs();
                    clients[event.peer] = std::move(session);
                    STRINGRA_LOG_DEBUG("net", "peer {} connected", event.peer);
                }
                break;
            case NetEventType::Disconnected:
                if (role == NetworkRole::Client && event.peer == serverPeer) {
                    serverPeer = kInvalidPeerId;
                    if (clientState != ClientConnectionState::Failed) {
                        clientState = ClientConnectionState::Disconnected;
                        lastError = "connection closed";
                        if (config.autoReconnect && !fatalError) {
                            nextReconnectMs = NowMs() + config.reconnectDelayMs;
                        }
                    }
                } else if (role == NetworkRole::Server) {
                    clients.erase(event.peer);
                    STRINGRA_LOG_DEBUG("net", "peer {} disconnected", event.peer);
                }
                break;
            case NetEventType::Received:
                if (!event.data.empty()) {
                    HandleMessage(event.peer, event.data.data(), event.data.size());
                }
                break;
            }
        }
    }

    // -----------------------------------------------------------------------
    // 复制
    // -----------------------------------------------------------------------
    std::vector<ReplicationEntry> CollectEntities() const {
        std::vector<ReplicationEntry> entries;
        if (world == nullptr) return entries;

        const auto view =
            world->Registry().view<stringra::scene::UuidComponent, stringra::scene::TransformComponent>();
        for (auto handle : view) {
            const auto* uuid = world->Registry().try_get<stringra::scene::UuidComponent>(handle);
            const auto* transform =
                world->Registry().try_get<stringra::scene::TransformComponent>(handle);
            if (uuid == nullptr || transform == nullptr) continue;

            ReplicationEntry entry;
            entry.uuid = uuid->uuid;
            if (const auto* name = world->Registry().try_get<stringra::scene::NameComponent>(handle)) {
                entry.name = name->name;
            }
            entry.position[0] = transform->position.x;
            entry.position[1] = transform->position.y;
            entry.position[2] = transform->position.z;
            entry.rotation[0] = transform->rotation.x;
            entry.rotation[1] = transform->rotation.y;
            entry.rotation[2] = transform->rotation.z;
            entry.rotation[3] = transform->rotation.w;
            entry.scale[0] = transform->scale.x;
            entry.scale[1] = transform->scale.y;
            entry.scale[2] = transform->scale.z;
            entries.push_back(std::move(entry));
        }
        return entries;
    }

    void BroadcastSnapshot(std::uint64_t now) {
        if (world == nullptr || transport == nullptr) return;
        const std::vector<ReplicationEntry> entries = CollectEntities();
        std::unordered_set<std::uint64_t> current;
        current.reserve(entries.size());
        for (const auto& entry : entries) current.insert(entry.uuid);

        for (auto& [peer, session] : clients) {
            if (!session.handshakeDone) continue;

            NetWriter writer;
            BeginMessage(writer, NetMessageId::Snapshot);
            writer.WriteU16(static_cast<std::uint16_t>(
                std::min<std::size_t>(entries.size(), 0xFFFFu)));
            const std::size_t count =
                std::min<std::size_t>(entries.size(), 0xFFFFu);
            for (std::size_t i = 0; i < count; ++i) {
                const ReplicationEntry& entry = entries[i];
                const bool spawn = session.knownEntities.find(entry.uuid) ==
                                   session.knownEntities.end();
                writer.WriteU64(entry.uuid);
                for (float value : entry.position) writer.WriteF32(value);
                for (float value : entry.rotation) writer.WriteF32(value);
                for (float value : entry.scale) writer.WriteF32(value);
                writer.WriteU8(spawn ? kSnapshotFlagSpawn : 0u);
                if (spawn) writer.WriteString(entry.name);
            }
            Send(peer, writer, config.reliableSnapshots);
            ++snapshotsSent;

            // 已销毁实体：已知集合 - 当前集合。
            for (auto it = session.knownEntities.begin(); it != session.knownEntities.end();) {
                if (current.find(*it) == current.end()) {
                    NetWriter destroy;
                    BeginMessage(destroy, NetMessageId::EntityDestroy);
                    destroy.WriteU64(*it);
                    Send(peer, destroy, true);
                    it = session.knownEntities.erase(it);
                } else {
                    ++it;
                }
            }
            for (const auto& entry : entries) session.knownEntities.insert(entry.uuid);
        }
        lastSnapshotMs = now;
    }

    void ServerTick(std::uint64_t now) {
        for (auto it = clients.begin(); it != clients.end();) {
            const bool timedOut = now >= it->second.lastReceiveMs &&
                                  now - it->second.lastReceiveMs > config.timeoutMs;
            if (timedOut) {
                STRINGRA_LOG_WARN("net", "client {} timeout", it->first);
                transport->Disconnect(it->first);
                it = clients.erase(it);
                continue;
            }
            ++it;
        }
        if (now - lastSnapshotMs >= config.snapshotIntervalMs) {
            BroadcastSnapshot(now);
        }
    }

    void AttemptReconnect(std::uint64_t now) {
        if (transport == nullptr) return;
        NetAddress serverAddress;
        serverAddress.host = config.address;
        serverAddress.port = config.port;
        const auto connectResult = transport->Connect(serverAddress, 2);
        if (!connectResult.ok()) {
            lastError = connectResult.error().message;
            nextReconnectMs = now + config.reconnectDelayMs;
            return;
        }
        serverPeer = connectResult.value();
        clientState = ClientConnectionState::Connecting;
        lastHeartbeatMs = now;
        lastAckMs = now;
        ++reconnectCount;
        STRINGRA_LOG_INFO("net", "reconnect attempt to {}:{} (peer {})", config.address,
                    config.port, serverPeer);
    }

    void ClientTick(std::uint64_t now) {
        if (clientState == ClientConnectionState::Handshaking ||
            clientState == ClientConnectionState::Connected) {
            if ((now >= lastHeartbeatMs && now - lastHeartbeatMs >= config.heartbeatIntervalMs)) {
                lastHeartbeatMs = now;
                NetWriter writer;
                BeginMessage(writer, NetMessageId::Heartbeat);
                writer.WriteU64(now);
                Send(serverPeer, writer, true);
            }
            if (now >= lastAckMs && now - lastAckMs > config.timeoutMs) {
                STRINGRA_LOG_WARN("net", "server timeout after {} ms", now - lastAckMs);
                lastError = "server timeout";
                transport->Disconnect(serverPeer);
                serverPeer = kInvalidPeerId;
                clientState = ClientConnectionState::Disconnected;
                if (config.autoReconnect && !fatalError) {
                    nextReconnectMs = now + config.reconnectDelayMs;
                }
            }
        } else if (clientState == ClientConnectionState::Disconnected && config.autoReconnect &&
                   !fatalError && now >= nextReconnectMs) {
            AttemptReconnect(now);
        }
    }

    void Tick(float /*deltaSeconds*/) {
        if (transport == nullptr) return;
        std::uint64_t now = NowMs();

        for (auto it = pendingClose.begin(); it != pendingClose.end();) {
            if (now >= it->closeAtMs) {
                transport->Disconnect(it->peer);
                clients.erase(it->peer);
                it = pendingClose.erase(it);
            } else {
                ++it;
            }
        }

        transport->Poll(0);
        ProcessEvents();

        // 事件处理会更新 lastReceive/lastAck；重新取时间，避免无符号差值下溢。
        now = NowMs();

        if (role == NetworkRole::Server) {
            ServerTick(now);
        } else if (role == NetworkRole::Client) {
            ClientTick(now);
        }
    }

    NetworkStatus Status() const {
        NetworkStatus status;
        status.role = role;
        status.clientState = clientState;
        status.listening = role == NetworkRole::Server;
        status.port = config.port;
        status.address = config.address;
        status.protocolVersion = config.protocolVersion;
        status.simulation = transport != nullptr ? transport->GetSimulation()
                                                 : config.simulation;
        status.reconnectCount = reconnectCount;
        status.lastError = lastError;
        status.snapshotsSent = snapshotsSent;
        status.snapshotsReceived = snapshotsReceived;
        status.clientCount = 0;

        if (transport == nullptr) return status;

        if (role == NetworkRole::Client) {
            const NetStats stats = transport->GetStats(serverPeer);
            status.rttMs = stats.rttMs;
            status.packetLossPercent = stats.packetLossPercent;
            status.messagesSent = stats.messagesSent;
            status.messagesReceived = stats.messagesReceived;
            status.bytesSent = stats.bytesSent;
            status.bytesReceived = stats.bytesReceived;
            status.simulatedDrops = stats.simulatedDrops;
        } else if (role == NetworkRole::Server) {
            std::uint64_t rttSum = 0;
            for (const auto& [peer, session] : clients) {
                if (!session.handshakeDone) continue;
                ++status.clientCount;
                const NetStats stats = transport->GetStats(peer);
                rttSum += stats.rttMs;
                status.messagesSent += stats.messagesSent;
                status.messagesReceived += stats.messagesReceived;
                status.bytesSent += stats.bytesSent;
                status.bytesReceived += stats.bytesReceived;
                status.simulatedDrops += stats.simulatedDrops;
                status.packetLossPercent += stats.packetLossPercent;
            }
            if (status.clientCount > 0) {
                status.rttMs = static_cast<std::uint32_t>(rttSum / status.clientCount);
                status.packetLossPercent /= static_cast<float>(status.clientCount);
            }
        }
        return status;
    }

    int SendCustom(std::uint64_t entity, std::uint16_t messageId, const void* data,
                   std::uint32_t size) {
        if (transport == nullptr || role == NetworkRole::Offline) return -1;
        if (size > 0 && data == nullptr) return -1;

        NetWriter writer;
        WriteCustomMessage(writer, entity, messageId, data, size);
        if (role == NetworkRole::Client) {
            if (clientState != ClientConnectionState::Connected) return -1;
            return Send(serverPeer, writer, true) ? 0 : -1;
        }
        bool sent = false;
        for (const auto& [peer, session] : clients) {
            if (!session.handshakeDone) continue;
            if (Send(peer, writer, true)) sent = true;
        }
        return sent ? 0 : -1;
    }

    std::uint32_t ReceiveCustom(std::uint64_t entity, std::uint16_t* outMessageId,
                                void* buffer, std::uint32_t capacity) {
        auto it = customQueue.find(entity);
        if (it == customQueue.end() || it->second.empty()) return 0;
        NetworkCustomMessage& message = it->second.front();
        const std::uint32_t size = static_cast<std::uint32_t>(message.data.size());
        if (outMessageId != nullptr) *outMessageId = message.messageId;
        if (capacity < size) return size;
        if (size > 0 && buffer != nullptr) {
            std::memcpy(buffer, message.data.data(), size);
        }
        it->second.pop_front();
        if (it->second.empty()) customQueue.erase(it);
        return size;
    }
};

// ===========================================================================
// NetworkRuntime 门面
// ===========================================================================

NetworkRuntime::NetworkRuntime() : impl_(std::make_unique<Impl>()) {}
NetworkRuntime::~NetworkRuntime() = default;

bool NetworkRuntime::StartServer(stringra::scene::World& world, const NetworkConfig& config) {
    return impl_->StartServer(world, config);
}

bool NetworkRuntime::StartClient(stringra::scene::World& world, const NetworkConfig& config) {
    return impl_->StartClient(world, config);
}

void NetworkRuntime::Stop() { impl_->Stop(); }

void NetworkRuntime::Tick(float deltaSeconds) { impl_->Tick(deltaSeconds); }

NetworkRole NetworkRuntime::Role() const { return impl_->role; }

bool NetworkRuntime::IsRunning() const { return impl_->role != NetworkRole::Offline; }

bool NetworkRuntime::IsConnected() const {
    if (impl_->role == NetworkRole::Server) return impl_->transport != nullptr;
    return impl_->role == NetworkRole::Client &&
           impl_->clientState == ClientConnectionState::Connected;
}

NetworkStatus NetworkRuntime::Status() const { return impl_->Status(); }

std::vector<NetworkClientInfo> NetworkRuntime::Clients() const {
    std::vector<NetworkClientInfo> result;
    if (impl_->role != NetworkRole::Server || impl_->transport == nullptr) return result;
    result.reserve(impl_->clients.size());
    for (const auto& [peer, session] : impl_->clients) {
        if (!session.handshakeDone) continue;
        const NetStats stats = impl_->transport->GetStats(peer);
        NetworkClientInfo info;
        info.peer = peer;
        info.rttMs = stats.rttMs;
        info.packetLossPercent = stats.packetLossPercent;
        info.messagesSent = stats.messagesSent;
        info.messagesReceived = stats.messagesReceived;
        result.push_back(info);
    }
    return result;
}

const std::string& NetworkRuntime::LastError() const { return impl_->lastError; }

void NetworkRuntime::SetSimulation(const NetSimulation& simulation) {
    impl_->config.simulation = simulation;
    if (impl_->transport != nullptr) impl_->transport->SetSimulation(simulation);
}

NetSimulation NetworkRuntime::Simulation() const {
    return impl_->transport != nullptr ? impl_->transport->GetSimulation()
                                       : impl_->config.simulation;
}

int NetworkRuntime::SendCustom(std::uint64_t entity, std::uint16_t messageId,
                               const void* data, std::uint32_t size) {
    return impl_->SendCustom(entity, messageId, data, size);
}

std::uint32_t NetworkRuntime::ReceiveCustom(std::uint64_t entity,
                                            std::uint16_t* outMessageId, void* buffer,
                                            std::uint32_t capacity) {
    return impl_->ReceiveCustom(entity, outMessageId, buffer, capacity);
}

} // namespace stringra::net
