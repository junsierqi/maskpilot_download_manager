#pragma once
#include "messages.h"

namespace maskpilot::ed2k {
struct KadPacket {
    std::uint8_t opcode = 0;
    Bytes payload;
};
struct KadContact {
    Hash id{};
    Ed2kEndpoint udp;
    std::uint16_t tcpPort = 0;
    std::uint8_t version = 0;
};
Hash kadTarget(const Hash& fileHash);
KadPacket decodeKadPacket(std::span<const std::uint8_t>);
Bytes kadBootstrapRequest();
Bytes kadLookupRequest(const Hash& target, const Hash& recipient);
Bytes kadSourceRequest(const Hash& target, std::uint64_t fileSize);
std::vector<KadContact> kadBootstrapResponse(const KadPacket&, const Ed2kEndpoint& sender);
std::vector<KadContact> kadLookupResponse(const KadPacket&, const Hash& target);
std::vector<Ed2kEndpoint> kadSourceResponse(const KadPacket&, const Hash& target, const Hash& sender,
                                            std::uint64_t fileSize);
} // namespace maskpilot::ed2k
