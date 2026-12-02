#include <charconv>
#include <maskpilot/domain/kad.h>
#include <set>
#include <stdexcept>

namespace maskpilot {
std::uint32_t kadIpv4Address(std::string_view text) {
    std::uint32_t result = 0;
    for (int part = 0; part < 4; ++part) {
        const auto dot = text.find('.');
        if ((part == 3) != (dot == text.npos))
            throw std::invalid_argument("Kad bootstrap requires a canonical IPv4 address.");
        const auto field = text.substr(0, dot);
        unsigned value = 0;
        const auto parsed = std::from_chars(field.data(), field.data() + field.size(), value);
        if (field.empty() || field.size() > 3 || (field.size() > 1 && field[0] == '0') || value > 255 ||
            parsed.ec != std::errc{} || parsed.ptr != field.data() + field.size())
            throw std::invalid_argument("Kad bootstrap requires a canonical IPv4 address.");
        result = (result << 8) | value;
        if (dot != text.npos)
            text.remove_prefix(dot + 1);
    }
    if ((result >> 24) == 0 || (result >> 24) >= 224 || result == 0xffffffffU)
        throw std::invalid_argument("Kad bootstrap requires a unicast IPv4 address.");
    return result;
}
std::string kadIpv4Text(std::uint32_t address) {
    return std::to_string(address >> 24) + '.' + std::to_string((address >> 16) & 255) + '.' +
           std::to_string((address >> 8) & 255) + '.' + std::to_string(address & 255);
}
bool kadPublicAddress(std::uint32_t ip) {
    const auto first = ip >> 24, second = (ip >> 16) & 255;
    return first != 0 && first != 10 && first != 127 && first < 224 &&
           !(first == 100 && second >= 64 && second <= 127) && !(first == 169 && second == 254) &&
           !(first == 172 && second >= 16 && second <= 31) && !(first == 192 && second == 168) &&
           !(first == 198 && (second == 18 || second == 19));
}
std::vector<Ed2kEndpoint> parseKadBootstrapFile(std::span<const std::uint8_t> bytes) {
    if (bytes.size() < 12 || bytes.size() > 1024 * 1024)
        throw std::invalid_argument("Kad nodes file is empty, truncated or exceeds 1 MiB.");
    std::size_t offset = 0;
    const auto u32 = [&]() {
        if (bytes.size() - offset < 4)
            throw std::invalid_argument("Truncated Kad nodes header.");
        std::uint32_t value = 0;
        for (unsigned n = 0; n < 4; ++n)
            value |= std::uint32_t(bytes[offset++]) << (n * 8);
        return value;
    };
    if (u32() != 0)
        throw std::invalid_argument("Legacy unversioned Kad nodes files are unsupported.");
    const auto version = u32();
    if (version < 1 || version > 3 || (version == 3 && u32() != 1))
        throw std::invalid_argument("Unsupported Kad nodes file version or edition.");
    const auto count = u32();
    const std::size_t record = version == 2 ? 34 : 25;
    if (count > 5000 || bytes.size() - offset != count * record)
        throw std::invalid_argument("Kad nodes count/length is invalid or exceeds 5000.");
    std::vector<Ed2kEndpoint> result;
    std::set<std::pair<std::uint32_t, std::uint16_t>> seen;
    for (std::uint32_t n = 0; n < count; ++n, offset += record) {
        const auto start = offset;
        offset += 16;
        const auto ip = u32();
        const auto port = std::uint16_t(bytes[offset] | (std::uint16_t(bytes[offset + 1]) << 8));
        const auto protocol = bytes[offset + 4];
        offset = start;
        if (protocol <= 1 || !port)
            continue;
        auto host = kadIpv4Text(ip);
        kadIpv4Address(host);
        if (seen.emplace(ip, port).second)
            result.push_back({std::move(host), port});
    }
    return result;
}
} // namespace maskpilot
