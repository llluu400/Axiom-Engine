#include "stringra/net/NetTransport.h"

#include "stringra/core/Log.h"
#include "stringra/net/NetProtocol.h"

#include <enet/enet.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <deque>
#include <mutex>
#include <random>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace stringra::net {

namespace {

std::mutex g_enetMutex;
int        g_enetRefs = 0;

std::uint64_t NowMs() {
    using namespace std::chrono;
    return static_cast<std::uint64_t>(
        duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

class ENetTransport final : public INetTransport {
public:
    ENetTransport() {
        std::lock_guard<std::mutex> lock(g_enetMutex);
        if (g_enetRefs == 0 && enet_initialize() != 0) {
            initialized_ = false;
        } else {
            initialized_ = true;
            ++g_enetRefs;
        }
        std::random_device device;
        rng_.seed(device());
    }

    ~ENetTransport() override {
        if (host_ != nullptr) {
            enet_host_destroy(host_);
            host_ = nullptr;
        }
        peers_.clear();
        ids_.clear();
        if (initialized_) {
            std::lock_guard<std::mutex> lock(g_enetMutex);
            if (--g_enetRefs == 0) enet_deinitialize();
        }
    }

    stringra::Result<void> Listen(const NetAddress& address, int maxPeers) override {
        if (!initialized_ || host_ != nullptr) {
            return stringra::MakeError(stringra::ErrorCode::InvalidArgument,
                                 "transport already initialized or ENet unavailable", "net");
        }
        if (maxPeers < 1) maxPeers = 1;

        ENetAddress enetAddress;
        enetAddress.host = ENET_HOST_ANY;
        enetAddress.port = address.port;
        if (!address.host.empty() && address.host != "0.0.0.0") {
            if (enet_address_set_host(&enetAddress, address.host.c_str()) != 0) {
                return stringra::MakeError(stringra::ErrorCode::InvalidArgument,
                                     "cannot resolve bind address: " + address.host, "net");
            }
        }

        host_ = enet_host_create(&enetAddress, maxPeers, 2, 0, 0);
        if (host_ == nullptr) {
            return stringra::MakeError(stringra::ErrorCode::IoError,
                                 "ENet host create failed (port in use?)", "net");
        }
        UpdateLocalPort();
        STRINGRA_LOG_INFO("net", "listen on {}:{} (maxPeers={})",
                    address.host.empty() ? "0.0.0.0" : address.host, LocalPort(), maxPeers);
        return stringra::Result<void>();
    }

    stringra::Result<NetPeerId> Connect(const NetAddress& address, int channelCount) override {
        if (!initialized_) {
            return stringra::MakeError(stringra::ErrorCode::Unsupported, "ENet unavailable", "net");
        }
        if (host_ == nullptr) {
            host_ = enet_host_create(nullptr, 1, channelCount < 2 ? 2 : channelCount, 0, 0);
            if (host_ == nullptr) {
                return stringra::MakeError(stringra::ErrorCode::IoError,
                                     "ENet client host create failed", "net");
            }
            UpdateLocalPort();
        }

        ENetAddress enetAddress;
        enetAddress.port = address.port;
        if (enet_address_set_host(&enetAddress, address.host.c_str()) != 0) {
            return stringra::MakeError(stringra::ErrorCode::InvalidArgument,
                                 "cannot resolve host: " + address.host, "net");
        }

        ENetPeer* peer = enet_host_connect(
            host_, &enetAddress, channelCount < 2 ? 2 : channelCount, 0);
        if (peer == nullptr) {
            return stringra::MakeError(stringra::ErrorCode::IoError,
                                 "no available ENet peer slot", "net");
        }
        const NetPeerId id = AssignPeer(peer);
        STRINGRA_LOG_INFO("net", "connecting to {}:{} (peer={})", address.host, address.port, id);
        return id;
    }

    void Disconnect(NetPeerId peerId) override {
        ENetPeer* peer = FindPeer(peerId);
        if (peer == nullptr) return;
        enet_peer_disconnect(peer, 0);
        if (host_ != nullptr) enet_host_flush(host_);
    }

    void Poll(std::uint32_t timeoutMs) override {
        FlushDelayed(NowMs());
        if (host_ == nullptr) return;

        std::uint32_t remaining = timeoutMs;
        ENetEvent event;
        while (true) {
            const int result = enet_host_service(host_, &event, remaining);
            if (result <= 0) break;
            remaining = 0;  // 第一轮可阻塞，之后只排空就绪事件

            switch (event.type) {
            case ENET_EVENT_TYPE_CONNECT: {
                const NetPeerId id = AssignPeer(event.peer);
                stats_.try_emplace(id);
                NetEvent out;
                out.type = NetEventType::Connected;
                out.peer = id;
                events_.push_back(std::move(out));
                break;
            }
            case ENET_EVENT_TYPE_DISCONNECT: {
                const NetPeerId id = PeerIdOf(event.peer);
                NetEvent out;
                out.type = NetEventType::Disconnected;
                out.peer = id;
                events_.push_back(std::move(out));
                RemovePeer(event.peer);
                break;
            }
            case ENET_EVENT_TYPE_RECEIVE: {
                const NetPeerId id = AssignPeer(event.peer);
                NetEvent out;
                out.type = NetEventType::Received;
                out.peer = id;
                if (event.packet != nullptr && event.packet->dataLength > 0) {
                    const auto* bytes = static_cast<const std::uint8_t*>(event.packet->data);
                    out.data.assign(bytes, bytes + event.packet->dataLength);
                }
                auto& st = stats_[id];
                ++st.messagesReceived;
                st.bytesReceived += out.data.size();
                enet_packet_destroy(event.packet);
                event.packet = nullptr;

                if (simulation_.latencyMs > 0) {
                    delayedIn_.push_back(DelayedEvent{
                        NowMs() + simulation_.latencyMs, std::move(out)});
                } else {
                    events_.push_back(std::move(out));
                }
                break;
            }
            default:
                break;
            }
        }
        FlushDelayed(NowMs());
    }

    stringra::Result<void> Send(NetPeerId peerId, const void* data, std::size_t size,
                          bool reliable) override {
        if (peerId == kInvalidPeerId || (data == nullptr && size > 0)) {
            return stringra::MakeError(stringra::ErrorCode::InvalidArgument, "invalid send arguments", "net");
        }
        if (FindPeer(peerId) == nullptr) {
            return stringra::MakeError(stringra::ErrorCode::NotFound, "peer not connected", "net");
        }
        if (size == 0) return stringra::Result<void>();

        auto& st = stats_[peerId];
        ++st.messagesSent;
        st.bytesSent += size;

        // 应用层丢包模拟：可靠消息交由 ENet 重传，不可靠消息直接丢失。
        if (simulation_.packetLoss > 0.0f) {
            const float roll = std::uniform_real_distribution<float>(0.0f, 1.0f)(rng_);
            if (roll < simulation_.packetLoss) {
                ++st.simulatedDrops;
                return stringra::Result<void>();
            }
        }

        std::vector<std::uint8_t> bytes(static_cast<const std::uint8_t*>(data),
                                        static_cast<const std::uint8_t*>(data) + size);
        if (simulation_.latencyMs > 0) {
            delayedOut_.push_back(Outgoing{NowMs() + simulation_.latencyMs, peerId,
                                           std::move(bytes), reliable});
            return stringra::Result<void>();
        }
        SendRaw(peerId, bytes, reliable);
        return stringra::Result<void>();
    }

    bool NextEvent(NetEvent& out) override {
        if (events_.empty()) return false;
        out = std::move(events_.front());
        events_.pop_front();
        return true;
    }

    [[nodiscard]] NetStats GetStats(NetPeerId peerId) const override {
        NetStats out;
        const auto it = stats_.find(peerId);
        if (it != stats_.end()) out = it->second;
        const ENetPeer* peer = FindPeer(peerId);
        if (peer != nullptr) {
            out.rttMs = peer->roundTripTime;
            out.packetsSent = peer->packetsSent;
            out.packetsLost = peer->packetsLost;
            const std::uint64_t total = out.packetsSent + out.packetsLost;
            out.packetLossPercent =
                total > 0 ? static_cast<float>(out.packetsLost) * 100.0f /
                                static_cast<float>(total)
                          : 0.0f;
        }
        return out;
    }

    void SetSimulation(const NetSimulation& simulation) override {
        simulation_.latencyMs = simulation.latencyMs;
        simulation_.packetLoss = std::clamp(simulation.packetLoss, 0.0f, 1.0f);
    }

    [[nodiscard]] NetSimulation GetSimulation() const override { return simulation_; }

    [[nodiscard]] std::size_t PeerCount() const override { return peers_.size(); }

    [[nodiscard]] std::uint16_t LocalPort() const override { return localPort_; }

private:
    struct Outgoing {
        std::uint64_t             dueMs = 0;
        NetPeerId                 peer = kInvalidPeerId;
        std::vector<std::uint8_t> data;
        bool                      reliable = false;
    };

    struct DelayedEvent {
        std::uint64_t dueMs = 0;
        NetEvent      event;
    };

    NetPeerId AssignPeer(ENetPeer* peer) {
        if (peer == nullptr) return kInvalidPeerId;
        auto it = ids_.find(peer);
        if (it != ids_.end()) return it->second;
        const NetPeerId id = nextPeerId_++;
        peer->data = reinterpret_cast<void*>(static_cast<std::uintptr_t>(id));
        peers_[id] = peer;
        ids_[peer] = id;
        return id;
    }

    NetPeerId PeerIdOf(ENetPeer* peer) const {
        if (peer == nullptr) return kInvalidPeerId;
        auto it = ids_.find(peer);
        return it != ids_.end() ? it->second : kInvalidPeerId;
    }

    ENetPeer* FindPeer(NetPeerId id) {
        auto it = peers_.find(id);
        return it != peers_.end() ? it->second : nullptr;
    }

    const ENetPeer* FindPeer(NetPeerId id) const {
        auto it = peers_.find(id);
        return it != peers_.end() ? it->second : nullptr;
    }

    void RemovePeer(ENetPeer* peer) {
        if (peer == nullptr) return;
        auto it = ids_.find(peer);
        if (it == ids_.end()) return;
        peers_.erase(it->second);
        ids_.erase(it);
    }

    void SendRaw(NetPeerId peerId, const std::vector<std::uint8_t>& data, bool reliable) {
        ENetPeer* peer = FindPeer(peerId);
        if (peer == nullptr || host_ == nullptr) return;
        ENetPacket* packet = enet_packet_create(
            data.data(), data.size(), reliable ? ENET_PACKET_FLAG_RELIABLE : 0);
        if (packet == nullptr) return;
        if (enet_peer_send(peer, reliable ? kChannelReliable : kChannelUnreliable, packet) != 0) {
            enet_packet_destroy(packet);
            return;
        }
        enet_host_flush(host_);
    }

    void FlushDelayed(std::uint64_t now) {
        while (!delayedOut_.empty() && delayedOut_.front().dueMs <= now) {
            Outgoing out = std::move(delayedOut_.front());
            delayedOut_.pop_front();
            SendRaw(out.peer, out.data, out.reliable);
        }
        while (!delayedIn_.empty() && delayedIn_.front().dueMs <= now) {
            events_.push_back(std::move(delayedIn_.front().event));
            delayedIn_.pop_front();
        }
    }

    void UpdateLocalPort() {
        if (host_ == nullptr) return;
        ENetAddress address;
        if (enet_socket_get_address(host_->socket, &address) == 0) {
            localPort_ = address.port;
        }
    }

    ENetHost*                                host_ = nullptr;
    bool                                     initialized_ = false;
    std::uint16_t                            localPort_ = 0;
    NetPeerId                                nextPeerId_ = 1;
    std::unordered_map<NetPeerId, ENetPeer*> peers_;
    std::unordered_map<ENetPeer*, NetPeerId> ids_;
    std::unordered_map<NetPeerId, NetStats>  stats_;
    std::deque<NetEvent>                     events_;
    std::deque<Outgoing>                     delayedOut_;
    std::deque<DelayedEvent>                 delayedIn_;
    NetSimulation                            simulation_{};
    std::mt19937                             rng_;
};

} // namespace

std::unique_ptr<INetTransport> CreateENetTransport() {
    return std::make_unique<ENetTransport>();
}

} // namespace stringra::net
