#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace maskpilot {
inline constexpr std::size_t maxTorrentMetadataBytes = 16 * 1024 * 1024;
inline constexpr std::size_t maxTorrentFiles = 20000;
using TorrentMetadata = std::shared_ptr<const std::vector<char>>;
struct TorrentOptions {
    TorrentMetadata metadata;
    bool allFiles = true;
    std::vector<int> selectedFiles;
    bool seedAfterDownload = false;
    std::int64_t uploadLimit = 0;
    std::vector<std::string> trackers, trackerSubscriptions;
    bool replaceTrackers = false;
    int trackerRefreshMinutes = 60;
    int seedRatioPermille = 0;
    std::int64_t seedSeconds = 0;
};
struct TorrentFile {
    int index = 0;
    std::string path;
    std::int64_t size = 0;
    bool padding = false;
};
struct TransferDescription {
    std::string name, infoHash;
    std::shared_ptr<const std::vector<TorrentFile>> files;
    std::vector<std::string> trackers;
    std::string trackerStatus;
};
std::string validateTorrentPath(const std::string& relativePath);
bool torrentFileWanted(const TorrentOptions& options, const TorrentFile& file);
std::string validateTorrentManagement(const TorrentOptions& options);
std::vector<std::string> parseTorrentTrackerList(std::string_view text, bool subscriptions = false);
std::string formatTorrentTrackerList(const std::vector<std::string>& urls);
std::vector<std::string> effectiveTorrentTrackers(const TorrentOptions& options,
                                                  const std::vector<std::string>& original,
                                                  const std::vector<std::string>& subscribed);
bool torrentSeedLimitReached(const TorrentOptions& options, std::int64_t selectedBytes, std::int64_t uploaded,
                             std::int64_t seededMilliseconds);
} // namespace maskpilot
