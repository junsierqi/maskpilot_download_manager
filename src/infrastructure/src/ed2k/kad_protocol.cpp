#include "kad_protocol.h"
#include <algorithm>
#include <maskpilot/domain/kad.h>
#include <stdexcept>

namespace maskpilot::ed2k {
namespace {
Hash hash(Reader& reader) {
    Hash result;
    const auto bytes = reader.take(16);
    std::copy(bytes.begin(), bytes.end(), result.begin());
    return result;
}
KadContact contact(Reader& reader) {
    KadContact value;
    value.id = hash(reader);
    value.udp.host = kadIpv4Text(reader.u32());
    value.udp.port = reader.u16();
    value.tcpPort = reader.u16();
    value.version = reader.u8();
    return value;
}
void expect(Reader& reader, const Hash& value) {
    if (hash(reader) != value)
        throw std::invalid_argument("Kad reply identifies a different target or node.");
}
bool usable(const KadContact& value) {
    try {
        kadIpv4Address(value.udp.host);
    } catch (const std::invalid_argument&) {
        return false;
    }
    return value.udp.port && value.version >= 2 && value.id != Hash{};
}
} // namespace
Hash kadTarget(const Hash& fileHash) {
    auto value = fileHash;
    for (std::size_t i = 0; i < value.size(); i += 4)
        std::reverse(value.begin() + i, value.begin() + i + 4);
    return value;
}
KadPacket decodeKadPacket(std::span<const std::uint8_t> wire) {
    if (wire.size() < 2 || wire.size() > 65507 || (wire[0] != 0xe4 && wire[0] != 0xe5))
        throw std::invalid_argument("Invalid Kad packet framing.");
    KadPacket packet;
    packet.opcode = wire[1];
    if (wire[0] == 0xe5)
        packet.payload = inflateBounded(wire.subspan(2), 65505);
    else
        packet.payload.assign(wire.begin() + 2, wire.end());
    return packet;
}
Bytes kadBootstrapRequest() { return {0xe4, 0x01}; }
Bytes kadLookupRequest(const Hash& target, const Hash& recipient) {
    Bytes bytes{0xe4, 0x21, 0x0b}; // Iterative lookup requests up to eleven closer contacts.
    bytes.insert(bytes.end(), target.begin(), target.end());
    bytes.insert(bytes.end(), recipient.begin(), recipient.end());
    return bytes;
}
Bytes kadSourceRequest(const Hash& target, std::uint64_t size) {
    Bytes bytes{0xe4, 0x34};
    bytes.insert(bytes.end(), target.begin(), target.end());
    append16(bytes, 0);
    append64(bytes, size);
    return bytes;
}
std::vector<KadContact> kadBootstrapResponse(const KadPacket& packet, const Ed2kEndpoint& sender) {
    if (packet.opcode != 0x09)
        throw std::invalid_argument("Unexpected Kad bootstrap response.");
    Reader reader(packet.payload);
    KadContact owner;
    owner.id = hash(reader);
    owner.udp = sender;
    owner.tcpPort = reader.u16();
    owner.version = reader.u8();
    const auto count = reader.u16();
    if (count > 64 || reader.remaining() != std::size_t(count) * 25)
        throw std::invalid_argument("Invalid Kad bootstrap contact count.");
    std::vector<KadContact> result;
    if (usable(owner))
        result.push_back(owner);
    for (unsigned i = 0; i < count; ++i) {
        auto value = contact(reader);
        if (usable(value))
            result.push_back(std::move(value));
    }
    reader.requireEnd();
    return result;
}
std::vector<KadContact> kadLookupResponse(const KadPacket& packet, const Hash& target) {
    if (packet.opcode != 0x29)
        throw std::invalid_argument("Unexpected Kad lookup response.");
    Reader reader(packet.payload);
    expect(reader, target);
    const auto count = reader.u8();
    if (count > 32 || reader.remaining() != std::size_t(count) * 25)
        throw std::invalid_argument("Invalid Kad lookup contact count.");
    std::vector<KadContact> result;
    for (unsigned i = 0; i < count; ++i) {
        auto value = contact(reader);
        if (usable(value))
            result.push_back(std::move(value));
    }
    reader.requireEnd();
    return result;
}
std::vector<Ed2kEndpoint> kadSourceResponse(const KadPacket& packet, const Hash& target, const Hash& sender,
                                            std::uint64_t size) {
    if (packet.opcode != 0x3b)
        throw std::invalid_argument("Unexpected Kad source response.");
    Reader reader(packet.payload);
    expect(reader, sender);
    expect(reader, target);
    const auto count = reader.u16();
    if (count > 128)
        throw std::invalid_argument("Kad source response exceeds 128 answers.");
    std::vector<Ed2kEndpoint> result;
    for (unsigned i = 0; i < count; ++i) {
        const auto identity = hash(reader);
        const auto tags = readTags(reader, true);
        const auto number = [&](std::uint8_t key) {
            const auto found = tags.find(key);
            return found == tags.end() ? std::uint64_t{} : found->second.number;
        };
        const auto ip = number(0xfe), port = number(0xfd), type = number(0xff);
        if ((type != 1 && type != 4) || !port || port > 65535 || ip > 0xffffffffULL ||
            (tags.contains(0x02) && number(0x02) != size) || number(0xf3) > 255)
            continue;
        Ed2kEndpoint endpoint;
        endpoint.host = kadIpv4Text(static_cast<std::uint32_t>(ip));
        endpoint.port = static_cast<std::uint16_t>(port);
        endpoint.cryptOptions = static_cast<std::uint8_t>(number(0xf3));
        if (endpoint.cryptOptions & 0x80)
            endpoint.clientHash = hashText(kadTarget(identity));
        try {
            kadIpv4Address(endpoint.host);
        } catch (const std::invalid_argument&) {
            continue;
        }
        if (result.size() < maxEd2kSources)
            result.push_back(std::move(endpoint));
    }
    reader.requireEnd();
    return result;
}
} // namespace maskpilot::ed2k
