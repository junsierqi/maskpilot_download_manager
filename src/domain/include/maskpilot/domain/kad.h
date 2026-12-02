#pragma once
#include <maskpilot/domain/ed2k.h>
#include <span>

namespace maskpilot {
// Canonical dotted IPv4, represented most-significant octet first. Throws on invalid input.
std::uint32_t kadIpv4Address(std::string_view text);
std::string kadIpv4Text(std::uint32_t address);
bool kadPublicAddress(std::uint32_t address);
// Explicit local bootstrap import; all supported contacts returned, no hidden sampling.
std::vector<Ed2kEndpoint> parseKadBootstrapFile(std::span<const std::uint8_t> bytes);
} // namespace maskpilot
