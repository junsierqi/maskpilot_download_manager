#include "../../src/infrastructure/src/ed2k/kad_protocol.h"
#include <gtest/gtest.h>
#include <maskpilot/domain/kad.h>
#include <maskpilot/domain/task.h>
#include <zlib.h>

using namespace maskpilot;
namespace wire = maskpilot::ed2k;
namespace {
wire::Bytes bytes(std::string_view hex) {
    wire::Bytes result;
    for (std::size_t i = 0; i < hex.size(); i += 2)
        result.push_back(static_cast<std::uint8_t>(std::stoul(std::string(hex.substr(i, 2)), nullptr, 16)));
    return result;
}
} // namespace
TEST(Kad, CanonicalAddressesAndProxyBoundaryAreExplicit) {
    EXPECT_EQ(kadIpv4Address("127.0.0.1"), 0x7f000001U);
    EXPECT_EQ(kadIpv4Text(0xdeadbeefU), "222.173.190.239");
    for (const auto* value :
         {"host.test", "127.0.0.1:1", "127.000.0.1", "256.0.0.1", "::1", "0.0.0.0", "224.0.0.1"})
        EXPECT_THROW(kadIpv4Address(value), std::invalid_argument);
    EXPECT_FALSE(kadPublicAddress(kadIpv4Address("127.0.0.1")));
    EXPECT_FALSE(kadPublicAddress(kadIpv4Address("10.20.30.40")));
    EXPECT_FALSE(kadPublicAddress(kadIpv4Address("192.168.1.1")));
    EXPECT_TRUE(kadPublicAddress(kadIpv4Address("8.8.8.8")));
    DownloadSpec spec;
    spec.url = "ed2k://|file|a.bin|3|a448017aaf21d8525fc10ae87aa6729d|/";
    spec.destination = "output.bin";
    spec.ed2k.kadNodes = {parseEd2kEndpoint("127.0.0.1:1234")};
    EXPECT_TRUE(validateSpec(spec).empty());
    spec.proxy = "http://127.0.0.1:1";
    EXPECT_FALSE(validateSpec(spec).empty());
    spec.ed2k.kadNodes.clear();
    EXPECT_TRUE(validateSpec(spec).empty());
    spec.url = "https://example.invalid/a";
    spec.ed2k.kadNodes = {parseEd2kEndpoint("127.0.0.1:1234")};
    EXPECT_FALSE(validateSpec(spec).empty());
}
TEST(Kad, BootstrapFileLayoutsAreExactAndNeverSilentlyTruncated) {
    const auto contact = bytes("0102030405060708090a0b0c0d0e0f10e55e04de4012361208");
    for (const auto* header :
         {"000000000100000001000000", "000000000200000001000000", "00000000030000000100000001000000"}) {
        auto file = bytes(header);
        file.insert(file.end(), contact.begin(), contact.end());
        if (file[4] == 2)
            file.insert(file.end(), 9, 0);
        const auto nodes = parseKadBootstrapFile(file);
        ASSERT_EQ(nodes.size(), 1);
        EXPECT_EQ(nodes[0].host, "222.4.94.229");
        EXPECT_EQ(nodes[0].port, 4672);
        auto truncated = file;
        truncated.pop_back();
        EXPECT_THROW(parseKadBootstrapFile(truncated), std::invalid_argument);
        file.push_back(0);
        EXPECT_THROW(parseKadBootstrapFile(file), std::invalid_argument);
    }
    for (const auto* header :
         {"000000000400000000000000", "000000000200000089130000", "00000000030000000000000000000000"})
        EXPECT_THROW(parseKadBootstrapFile(bytes(header)), std::invalid_argument);
}
TEST(Kad, WordOrderAndLookupRequestsMatchIndependentWireVectors) {
    const auto target = wire::kadTarget(wire::parseHash("a448017aaf21d8525fc10ae87aa6729d"));
    EXPECT_EQ(wire::hashText(target), "7a0148a452d821afe80ac15f9d72a67a");
    EXPECT_EQ(wire::kadBootstrapRequest(), bytes("e401"));
    const auto request = wire::kadSourceRequest(target, 3);
    EXPECT_EQ(request, bytes("e4347a0148a452d821afe80ac15f9d72a67a00000300000000000000"));
    auto reply = wire::KadPacket{0x29, wire::Bytes(target.begin(), target.end())};
    reply.payload.push_back(0);
    EXPECT_TRUE(wire::kadLookupResponse(reply, target).empty());
    reply.payload[0] ^= 1;
    EXPECT_THROW(wire::kadLookupResponse(reply, target), std::invalid_argument);
}
TEST(Kad, SourceRepliesRequireTargetSenderTypeAndBoundedTags) {
    const auto target = wire::kadTarget(wire::parseHash("a448017aaf21d8525fc10ae87aa6729d"));
    const auto sender = wire::parseHash("11111111111111111111111111111111");
    wire::Bytes payload(sender.begin(), sender.end());
    payload.insert(payload.end(), target.begin(), target.end());
    const auto suffix = bytes("01002222222222222222222222222222222203090100ff04030100fe0100007f080100fd3612");
    payload.insert(payload.end(), suffix.begin(), suffix.end());
    wire::KadPacket packet{0x3b, payload};
    const auto sources = wire::kadSourceResponse(packet, target, sender, 3);
    ASSERT_EQ(sources.size(), 1);
    EXPECT_EQ(sources[0].host, "127.0.0.1");
    EXPECT_EQ(sources[0].port, 4662);
    auto wrong = packet;
    wrong.payload[16] ^= 1;
    EXPECT_THROW(wire::kadSourceResponse(wrong, target, sender, 3), std::invalid_argument);
    wrong = packet;
    wrong.payload[0] ^= 1;
    EXPECT_THROW(wire::kadSourceResponse(wrong, target, sender, 3), std::invalid_argument);
    packet.payload.pop_back();
    EXPECT_THROW(wire::kadSourceResponse(packet, target, sender, 3), std::invalid_argument);
}
TEST(Kad, CompressedPacketsHaveIndependentHardDecompressionBounds) {
    wire::Bytes body(1024, 0x42), packed(compressBound(static_cast<uLong>(body.size())));
    uLongf size = static_cast<uLongf>(packed.size());
    ASSERT_EQ(compress2(packed.data(), &size, body.data(), static_cast<uLong>(body.size()), Z_BEST_SPEED),
              Z_OK);
    packed.resize(size);
    wire::Bytes packet{0xe5, 0x09};
    packet.insert(packet.end(), packed.begin(), packed.end());
    EXPECT_EQ(wire::decodeKadPacket(packet).payload, body);
    body.resize(65506);
    packed.resize(compressBound(static_cast<uLong>(body.size())));
    size = static_cast<uLongf>(packed.size());
    ASSERT_EQ(compress2(packed.data(), &size, body.data(), static_cast<uLong>(body.size()), Z_BEST_SPEED),
              Z_OK);
    packet.assign({0xe5, 0x09});
    packet.insert(packet.end(), packed.begin(), packed.begin() + size);
    EXPECT_THROW(wire::decodeKadPacket(packet), std::invalid_argument);
    EXPECT_THROW(
        wire::kadBootstrapResponse(wire::decodeKadPacket(bytes("e40900")), parseEd2kEndpoint("127.0.0.1:1")),
        std::invalid_argument);
}
