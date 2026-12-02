#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace maskpilot {
inline constexpr std::size_t maxAlternativeMirrors = 16;
inline constexpr std::size_t maxMirrorConfigurationBytes = 128 * 1024;
struct MirrorOptions {
    std::vector<std::string> urls;
    std::int64_t expectedBytes = -1;
    bool operator==(const MirrorOptions&) const = default;
};
struct DownloadSpec;
bool hasMirrors(const MirrorOptions&);
std::string validateMirrors(const DownloadSpec&);
std::vector<std::string> parseMirrorUrls(const std::string&);
std::string formatMirrorUrls(const std::vector<std::string>&);
std::string encodeMirrors(const MirrorOptions&);
MirrorOptions decodeMirrors(const std::string&);
} // namespace maskpilot
