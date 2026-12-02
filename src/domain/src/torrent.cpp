#include <algorithm>
#include <cctype>
#include <filesystem>
#include <limits>
#include <maskpilot/domain/proxy.h>
#include <maskpilot/domain/torrent.h>
#include <set>
#include <stdexcept>
#include <system_error>

namespace maskpilot {
std::string validateTorrentPath(const std::string& relativePath) {
    if (relativePath.empty() || relativePath.size() > 8192 || relativePath.front() == '/' ||
        relativePath.front() == '\\' || relativePath.find(':') != std::string::npos)
        return "Torrent contains an absolute, empty or unsupported file path.";
    auto text = relativePath;
    std::replace(text.begin(), text.end(), '\\', '/');
    std::size_t begin = 0;
    while (begin < text.size()) {
        const auto end = text.find('/', begin);
        const auto component = text.substr(begin, end == std::string::npos ? end : end - begin);
        if (component.empty() || component == "." || component == ".." || component.back() == '.' ||
            component.back() == ' ' || component.find_first_of("<>\"|?*") != std::string::npos ||
            std::any_of(component.begin(), component.end(),
                        [](unsigned char c) { return c < 32 || c == 127; }))
            return "Torrent contains an unsafe file path component.";
        std::string lower = component;
        std::transform(lower.begin(), lower.end(), lower.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (lower.starts_with(".maskpilot"))
            return "Torrent file path conflicts with reserved recovery files.";
        const auto base = lower.substr(0, lower.find('.'));
        if (base == "con" || base == "prn" || base == "aux" || base == "nul" || base == "conin$" ||
            base == "conout$" ||
            (base.size() == 4 && (base.starts_with("com") || base.starts_with("lpt")) && base[3] >= '1' &&
             base[3] <= '9') ||
            ((base.starts_with("com") || base.starts_with("lpt")) &&
             (base.substr(3) == "\xC2\xB9" || base.substr(3) == "\xC2\xB2" || base.substr(3) == "\xC2\xB3")))
            return "Torrent contains a reserved Windows device name.";
        try {
            const std::filesystem::path path(std::u8string(component.begin(), component.end()));
            if (path.native().size() > 255)
                return "Torrent file path component is too long.";
        } catch (const std::system_error&) {
            return "Torrent file path contains invalid Unicode.";
        }
        if (end == std::string::npos)
            return {};
        begin = end + 1;
    }
    return "Torrent file path ends with a directory separator.";
}
bool torrentFileWanted(const TorrentOptions& options, const TorrentFile& file) {
    return !file.padding &&
           (options.allFiles || std::find(options.selectedFiles.begin(), options.selectedFiles.end(),
                                          file.index) != options.selectedFiles.end());
}
namespace {
bool trackerUrl(std::string_view value, bool subscription) {
    if (value.empty() || value.size() > 4096 || value.find_first_of("#\\") != value.npos ||
        std::any_of(value.begin(), value.end(), [](unsigned char c) { return c <= 32 || c >= 127; }))
        return false;
    const auto separator = value.find("://");
    const auto scheme = value.substr(0, separator);
    if (separator == value.npos ||
        (scheme != "http" && scheme != "https" && (subscription || scheme != "udp")))
        return false;
    const auto end = value.find_first_of("/?", separator + 3);
    const auto authority = value.substr(separator + 3, end == value.npos ? end : end - separator - 3);
    try {
        // Reuse the strict host/port grammar, including bracketed IPv6 and no URL credentials.
        parseProxyEndpoint(std::string(scheme == "udp" ? "http" : scheme) + "://" + std::string(authority));
        if (scheme == "udp" &&
            (authority.empty() || authority.back() == ']' || authority.find(':') == authority.npos))
            return false;
        return true;
    } catch (const std::invalid_argument&) {
        return false;
    }
}
} // namespace
std::vector<std::string> parseTorrentTrackerList(std::string_view text, bool subscriptions) {
    if (text.size() > 1024 * 1024)
        throw std::invalid_argument("Tracker URL list exceeds 1 MiB.");
    std::vector<std::string> result;
    std::set<std::string> seen;
    while (!text.empty()) {
        const auto newline = text.find('\n');
        auto line = text.substr(0, newline);
        while (!line.empty() && (line.front() == ' ' || line.front() == '\t' || line.front() == '\r'))
            line.remove_prefix(1);
        while (!line.empty() && (line.back() == ' ' || line.back() == '\t' || line.back() == '\r'))
            line.remove_suffix(1);
        if (!line.empty() && !line.starts_with('#')) {
            if (!trackerUrl(line, subscriptions))
                throw std::invalid_argument("Use an ASCII HTTP/HTTPS Tracker URL (UDP also allowed for "
                                            "Trackers), without credentials or fragments.");
            if (seen.insert(std::string(line)).second)
                result.emplace_back(line);
            if (result.size() > (subscriptions ? 4U : 256U))
                throw std::invalid_argument("Tracker list exceeds its supported URL count.");
        }
        if (newline == text.npos)
            break;
        text.remove_prefix(newline + 1);
    }
    return result;
}
std::string formatTorrentTrackerList(const std::vector<std::string>& urls) {
    std::string text;
    for (const auto& url : urls) {
        if (!text.empty())
            text += '\n';
        text += url;
    }
    return text;
}
std::string validateTorrentManagement(const TorrentOptions& options) {
    if (options.trackers.size() > 256 || options.trackerSubscriptions.size() > 4 ||
        options.trackerRefreshMinutes < 1 || options.trackerRefreshMinutes > 1440 ||
        options.seedRatioPermille < 0 || options.seedRatioPermille > 1000000 || options.seedSeconds < 0 ||
        options.seedSeconds > 31536000)
        return "Torrent Tracker or seeding limits are outside supported bounds.";
    for (const auto& url : options.trackers)
        if (!trackerUrl(url, false))
            return "Invalid explicit Tracker URL.";
    for (const auto& url : options.trackerSubscriptions)
        if (!trackerUrl(url, true))
            return "Invalid HTTP/HTTPS Tracker subscription URL.";
    return {};
}
std::vector<std::string> effectiveTorrentTrackers(const TorrentOptions& options,
                                                  const std::vector<std::string>& original,
                                                  const std::vector<std::string>& subscribed) {
    if (const auto error = validateTorrentManagement(options); !error.empty())
        throw std::invalid_argument(error);
    std::vector<std::string> result;
    std::set<std::string> seen;
    const auto append = [&](const auto& urls) {
        for (const auto& url : urls)
            if (seen.insert(url).second) {
                if (result.size() == 256)
                    throw std::invalid_argument("Combined Tracker list exceeds 256 URLs.");
                result.push_back(url);
            }
    };
    if (!options.replaceTrackers)
        append(original);
    append(options.trackers);
    append(subscribed);
    return result;
}
bool torrentSeedLimitReached(const TorrentOptions& options, std::int64_t selectedBytes, std::int64_t uploaded,
                             std::int64_t seededMilliseconds) {
    if (!options.seedAfterDownload)
        return true;
    if (options.seedSeconds > 0 && seededMilliseconds / 1000 >= options.seedSeconds)
        return true;
    if (options.seedRatioPermille <= 0 || selectedBytes <= 0 || uploaded < 0)
        return false;
    // Compare against ceil(selectedBytes * ratio / 1000) without overflow or
    // floating-point rounding near large file sizes.
    const auto ratio = static_cast<std::int64_t>(options.seedRatioPermille);
    const auto whole = selectedBytes / 1000;
    const auto fraction = ((selectedBytes % 1000) * ratio + 999) / 1000;
    const auto maximum = std::numeric_limits<std::int64_t>::max();
    if (whole > maximum / ratio)
        return false;
    const auto required = whole * ratio;
    return required <= maximum - fraction && uploaded >= required + fraction;
}
} // namespace maskpilot
