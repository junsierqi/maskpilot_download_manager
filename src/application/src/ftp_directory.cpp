#include <algorithm>
#include <charconv>
#include <maskpilot/application/ftp_directory.h>
#include <set>
#include <stdexcept>

namespace maskpilot {
namespace {
std::string folded(std::string value) {
    for (auto& c : value)
        if (c >= 'A' && c <= 'Z')
            c += 'a' - 'A';
    return value;
}
bool utf8Name(std::string_view text) {
    for (std::size_t i = 0; i < text.size();) {
        const auto first = static_cast<unsigned char>(text[i++]);
        if (first < 0x80)
            continue;
        const int count = first >= 0xc2 && first <= 0xdf   ? 1
                          : first >= 0xe0 && first <= 0xef ? 2
                          : first >= 0xf0 && first <= 0xf4 ? 3
                                                           : -1;
        if (count < 0 || text.size() - i < static_cast<std::size_t>(count))
            return false;
        const auto next = static_cast<unsigned char>(text[i]);
        if ((first == 0xe0 && next < 0xa0) || (first == 0xed && next >= 0xa0) ||
            (first == 0xf0 && next < 0x90) || (first == 0xf4 && next >= 0x90))
            return false;
        for (int n = 0; n < count; ++n)
            if ((static_cast<unsigned char>(text[i++]) & 0xc0) != 0x80)
                return false;
    }
    return true;
}
} // namespace
std::vector<FtpDirectoryEntry> parseFtpDirectoryListing(std::string_view listing) {
    if (listing.size() > maxFtpDirectoryListingBytes)
        throw std::invalid_argument("FTP directory listing exceeds 1 MiB.");
    std::vector<FtpDirectoryEntry> result;
    std::set<std::string> names;
    while (!listing.empty()) {
        const auto end = listing.find('\n');
        auto line = listing.substr(0, end);
        listing = end == listing.npos ? std::string_view{} : listing.substr(end + 1);
        if (line.ends_with('\r'))
            line.remove_suffix(1);
        if (line.empty())
            continue;
        const auto separator = line.find(' ');
        if (separator == line.npos || separator == 0 || line[separator - 1] != ';')
            throw std::invalid_argument("Server returned an invalid MLSD directory listing.");
        auto facts = line.substr(0, separator);
        const auto name = std::string(line.substr(separator + 1));
        std::string type;
        std::int64_t size = -1;
        bool sawSize = false;
        while (!facts.empty()) {
            const auto semicolon = facts.find(';');
            const auto fact = facts.substr(0, semicolon);
            facts.remove_prefix(semicolon + 1);
            const auto equals = fact.find('=');
            if (equals == fact.npos || equals == 0)
                throw std::invalid_argument("Server returned invalid MLSD facts.");
            const auto key = folded(std::string(fact.substr(0, equals)));
            const auto value = fact.substr(equals + 1);
            if (key == "type") {
                if (!type.empty())
                    throw std::invalid_argument("Server returned duplicate MLSD type facts.");
                type = folded(std::string(value));
            } else if (key == "size") {
                if (sawSize)
                    throw std::invalid_argument("Server returned duplicate MLSD size facts.");
                sawSize = true;
                const auto parsed = std::from_chars(value.data(), value.data() + value.size(), size);
                if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() || size < 0)
                    throw std::invalid_argument("Server returned an invalid FTP file size.");
            }
        }
        if (type == "cdir" || type == "pdir")
            continue;
        if (type != "file" && type != "dir")
            throw std::invalid_argument("FTP directory contains a link or unsupported entry type.");
        if (!utf8Name(name) || name.find_first_of("/\\") != name.npos || !validateTorrentPath(name).empty())
            throw std::invalid_argument("FTP directory contains an unsafe file name.");
        if (!names.insert(folded(name)).second)
            throw std::invalid_argument("FTP directory contains conflicting file names.");
        if (type == "file" && size < 0)
            throw std::invalid_argument("FTP directory file is missing its size.");
        if (result.size() >= maxFtpDirectoryFiles + 1024)
            throw std::invalid_argument("FTP directory contains too many entries.");
        result.push_back({name, type == "dir", std::max<std::int64_t>(0, size)});
    }
    std::sort(result.begin(), result.end(), [](const auto& a, const auto& b) { return a.name < b.name; });
    return result;
}
void validateFtpDirectoryRequest(const DownloadSpec& spec) {
    if (!isFtpUrl(spec.url) || sourceKind(spec) != TransferKind::Ftp ||
        spec.url.find_first_of("?#") != std::string::npos || !spec.expectedSha256.empty())
        throw std::invalid_argument("Choose an FTP/FTPS directory without a query, fragment or file digest.");
    if (const auto error = validateSpec(spec); !error.empty())
        throw std::invalid_argument(error);
    // Enumeration never creates directories or follows existing output links.
    auto path = std::filesystem::absolute(spec.destination).lexically_normal();
    while (!path.empty()) {
        std::error_code error;
        const auto status = std::filesystem::symlink_status(path, error);
        if (error && error != std::errc::no_such_file_or_directory)
            throw std::invalid_argument("Cannot inspect FTP output directory.");
        if (std::filesystem::is_symlink(status) ||
            (std::filesystem::exists(status) && !std::filesystem::is_directory(status)))
            throw std::invalid_argument(
                "Choose an output directory without linked or non-directory ancestors.");
        const auto parent = path.parent_path();
        if (parent == path)
            break;
        path = parent;
    }
}
} // namespace maskpilot
