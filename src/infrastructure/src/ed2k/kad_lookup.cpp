#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
#include "../network/curl_runtime.h"
#include "kad_lookup.h"
#include <algorithm>
#include <array>
#include <maskpilot/domain/kad.h>
#include <set>
#include <stdexcept>

namespace maskpilot::ed2k {
namespace {
using Clock = std::chrono::steady_clock;
#ifdef _WIN32
using SocketHandle = SOCKET;
constexpr auto invalidSocket = INVALID_SOCKET;
bool wouldBlock() { return WSAGetLastError() == WSAEWOULDBLOCK; }
void closeSocket(SocketHandle value) { closesocket(value); }
#else
using SocketHandle = int;
constexpr auto invalidSocket = -1;
bool wouldBlock() { return errno == EAGAIN || errno == EWOULDBLOCK; }
void closeSocket(SocketHandle value) { close(value); }
#endif
struct Socket {
    SocketHandle value = invalidSocket;
    Socket() {
        network::initializeCurl();
#ifdef _WIN32
        value = WSASocketW(AF_INET, SOCK_DGRAM, IPPROTO_UDP, nullptr, 0,
                           WSA_FLAG_OVERLAPPED | WSA_FLAG_NO_HANDLE_INHERIT);
#elif defined(SOCK_CLOEXEC)
        value = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, IPPROTO_UDP);
#else
        value = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
#endif
        if (value == invalidSocket)
            throw std::runtime_error("Cannot create Kad UDP socket.");
        bool configured = false;
#ifdef _WIN32
        unsigned long enabled = 1;
        configured = ioctlsocket(value, FIONBIO, &enabled) == 0;
#else
        const auto flags = fcntl(value, F_GETFL, 0);
        configured = flags >= 0 && fcntl(value, F_SETFL, flags | O_NONBLOCK) == 0 &&
                     fcntl(value, F_SETFD, FD_CLOEXEC) == 0;
#endif
        sockaddr_in local{};
        local.sin_family = AF_INET;
        if (!configured || bind(value, reinterpret_cast<const sockaddr*>(&local), sizeof(local)) != 0) {
            closeSocket(value);
            value = invalidSocket;
            throw std::runtime_error("Cannot bind nonblocking Kad UDP socket.");
        }
    }
    ~Socket() {
        if (value != invalidSocket)
            closeSocket(value);
    }
};
std::string endpointKey(const Ed2kEndpoint& endpoint) {
    return endpoint.host + ':' + std::to_string(endpoint.port);
}
Hash distance(Hash id, const Hash& target) {
    // Wire IDs contain little-endian words; lexical XOR ordering uses canonical words.
    id = kadTarget(id);
    const auto canonical = kadTarget(target);
    for (std::size_t i = 0; i < id.size(); ++i)
        id[i] ^= canonical[i];
    return id;
}
} // namespace
struct KadLookup::Impl {
    Socket socket;
    Ed2kFileLink link;
    Hash target;
    std::shared_ptr<Ed2kResources> resources;
    std::vector<Ed2kEndpoint> bootstrap;
    struct Node {
        KadContact contact;
        bool looked = false, searched = false;
    };
    std::vector<Node> nodes;
    struct Pending {
        Ed2kEndpoint endpoint;
        std::uint8_t opcode;
        Hash sender;
        Clock::time_point until;
    };
    std::vector<Pending> pending;
    std::set<std::string> booted, foundSources;
    Clock::time_point roundStarted = Clock::now(), nextRound{};
    unsigned queries = 0, responses = 0, rejected = 0;
    bool local = false;
    std::string issue;
    Impl(const DownloadSpec& spec, const Ed2kFileLink& value, std::shared_ptr<Ed2kResources> shared)
        : link(value), target(kadTarget(parseHash(value.hash))), resources(std::move(shared)),
          bootstrap(spec.ed2k.kadNodes) {
        // The public constructor checks the route before even constructing this socket.
        local = !bootstrap.empty() && std::all_of(bootstrap.begin(), bootstrap.end(), [](const auto& e) {
            return !kadPublicAddress(kadIpv4Address(e.host));
        });
    }
    bool allowed(const Ed2kEndpoint& endpoint) const {
        try {
            const auto ip = kadIpv4Address(endpoint.host);
            return endpoint.port && (local || kadPublicAddress(ip));
        } catch (const std::invalid_argument&) {
            return false;
        }
    }
    void add(KadContact contact) {
        if (!allowed(contact.udp))
            return;
        const auto found = std::find_if(nodes.begin(), nodes.end(), [&](const auto& node) {
            return node.contact.udp.host == contact.udp.host && node.contact.udp.port == contact.udp.port;
        });
        if (found == nodes.end() && nodes.size() < 256)
            nodes.push_back({std::move(contact)});
    }
    bool send(const Ed2kEndpoint& endpoint, std::uint8_t reply, const Hash& sender, const Bytes& bytes) {
        if (pending.size() >= 3 || queries >= 96 || !resources->allowKadSend())
            return false;
        sockaddr_in remote{};
        remote.sin_family = AF_INET;
        remote.sin_port = htons(endpoint.port);
        remote.sin_addr.s_addr = htonl(kadIpv4Address(endpoint.host));
        const auto sent =
            sendto(socket.value, reinterpret_cast<const char*>(bytes.data()), static_cast<int>(bytes.size()),
                   0, reinterpret_cast<const sockaddr*>(&remote), sizeof(remote));
        if (sent != static_cast<int>(bytes.size())) {
            if (wouldBlock())
                return false;
            issue = "Kad UDP send failed; no alternate route was used.";
        }
        ++queries;
        pending.push_back({endpoint, reply, sender, Clock::now() + std::chrono::seconds(4)});
        return true;
    }
    std::vector<Ed2kEndpoint> tick() {
        const auto now = Clock::now();
        if (nextRound != Clock::time_point{} && now >= nextRound) {
            pending.clear();
            nodes.clear();
            booted.clear();
            queries = 0;
            roundStarted = now;
            nextRound = {};
        }
        std::erase_if(pending, [&](const auto& item) { return item.until <= now; });
        std::vector<Ed2kEndpoint> result;
        std::array<std::uint8_t, 65536> buffer;
        for (unsigned i = 0; i < 16; ++i) {
            sockaddr_in remote{};
#ifdef _WIN32
            int addressBytes = sizeof(remote);
#else
            socklen_t addressBytes = sizeof(remote);
#endif
            const auto length = recvfrom(socket.value, reinterpret_cast<char*>(buffer.data()),
                                         static_cast<int>(buffer.size()), 0,
                                         reinterpret_cast<sockaddr*>(&remote), &addressBytes);
            if (length < 0) {
                if (!wouldBlock())
                    issue = "Kad UDP receive failed; TCP sources remain independent.";
                break;
            }
            const Ed2kEndpoint endpoint{kadIpv4Text(ntohl(remote.sin_addr.s_addr)), ntohs(remote.sin_port)};
            auto tracked = std::find_if(pending.begin(), pending.end(), [&](const auto& item) {
                return item.endpoint.host == endpoint.host && item.endpoint.port == endpoint.port;
            });
            if (tracked == pending.end())
                continue;
            try {
                auto packet = decodeKadPacket(std::span(buffer).first(static_cast<std::size_t>(length)));
                // Routing and source requests to one node may overlap. Match both fields,
                // while retaining the endpoint check before any decompression.
                tracked = std::find_if(pending.begin(), pending.end(), [&](const auto& item) {
                    return item.endpoint.host == endpoint.host && item.endpoint.port == endpoint.port &&
                           item.opcode == packet.opcode;
                });
                if (tracked == pending.end())
                    continue;
                if (packet.opcode == 0x09) {
                    for (auto contact : kadBootstrapResponse(packet, endpoint))
                        add(std::move(contact));
                } else if (packet.opcode == 0x29) {
                    for (auto contact : kadLookupResponse(packet, target))
                        add(std::move(contact));
                } else {
                    for (auto source : kadSourceResponse(packet, target, tracked->sender, link.size)) {
                        if (allowed(source) && foundSources.size() < maxEd2kSources &&
                            foundSources.insert(endpointKey(source)).second)
                            result.push_back(std::move(source));
                    }
                }
                ++responses;
                // Source results may arrive in several datagrams for one request. Keep that bound window.
                if (packet.opcode != 0x3b)
                    pending.erase(tracked);
            } catch (const std::invalid_argument&) {
                ++rejected;
            }
        }
        if (now - roundStarted >= std::chrono::seconds(90) || queries >= 96) {
            if (nextRound == Clock::time_point{})
                nextRound = now + std::chrono::minutes(5);
            return result;
        }
        // Bootstrap a few explicit nodes, then spend the bounded round near the target.
        if (nodes.empty() || booted.size() < std::min<std::size_t>(3, bootstrap.size())) {
            for (const auto& endpoint : bootstrap)
                if (!booted.contains(endpointKey(endpoint))) {
                    if (send(endpoint, 0x09, {}, kadBootstrapRequest()))
                        booted.insert(endpointKey(endpoint));
                    return result;
                }
        }
        std::sort(nodes.begin(), nodes.end(), [&](const auto& a, const auto& b) {
            return distance(a.contact.id, target) < distance(b.contact.id, target);
        });
        // Query peers closest to the file key; alternate routing expansion and source requests.
        for (std::size_t i = 0; i < nodes.size(); ++i) {
            auto& node = nodes[i];
            if (!node.looked) {
                if (send(node.contact.udp, 0x29, node.contact.id, kadLookupRequest(target, node.contact.id)))
                    node.looked = true;
                return result;
            }
            if (i < 16 && !node.searched && node.contact.version >= 3) {
                if (send(node.contact.udp, 0x3b, node.contact.id, kadSourceRequest(target, link.size)))
                    node.searched = true;
                return result;
            }
        }
        if (pending.empty() && nextRound == Clock::time_point{})
            nextRound = now + std::chrono::minutes(5);
        return result;
    }
};
KadLookup::KadLookup(const DownloadSpec& spec, const Ed2kFileLink& link,
                     std::shared_ptr<Ed2kResources> resources) {
    if (!spec.proxy.empty() || spec.ed2k.kadNodes.empty())
        throw std::invalid_argument("Kad requires explicit bootstrap nodes and direct UDP routing.");
    if (const auto error = validateEd2kOptions(spec.ed2k); !error.empty())
        throw std::invalid_argument(error);
    impl_ = std::make_unique<Impl>(spec, link, std::move(resources));
}
KadLookup::~KadLookup() = default;
std::vector<Ed2kEndpoint> KadLookup::tick() { return impl_->tick(); }
std::string KadLookup::status() const {
    return "Kad: " + std::to_string(impl_->responses) + " replies, " +
           std::to_string(impl_->foundSources.size()) + " sources, " + std::to_string(impl_->rejected) +
           " rejected packets." + (impl_->issue.empty() ? std::string{} : " " + impl_->issue);
}
} // namespace maskpilot::ed2k
