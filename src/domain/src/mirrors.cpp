#include <algorithm>
#include <charconv>
#include <maskpilot/domain/task.h>
#include <set>
#include <stdexcept>

namespace maskpilot {
namespace {
bool httpUrl(const std::string& url) {
    if (url.size() > 8192 || url.find('#') != url.npos ||
        !(url.starts_with("http://") || url.starts_with("https://")))
        return false;
    DownloadSpec plain;
    plain.url = url;
    plain.destination = "mirror-validation.bin";
    return validateSpec(plain).empty();
}
bool shape(const MirrorOptions& options) {
    if (options.urls.size() > maxAlternativeMirrors || options.expectedBytes < -1 ||
        options.expectedBytes > 9007199254740991LL)
        return false;
    std::size_t bytes = 0;
    std::set<std::string> unique;
    for (const auto& url : options.urls) {
        bytes += url.size() + 1;
        if (bytes > maxMirrorConfigurationBytes - 32 || !httpUrl(url) || !unique.insert(url).second)
            return false;
    }
    return true;
}
} // namespace
bool hasMirrors(const MirrorOptions& options) { return options != MirrorOptions{}; }
std::string validateMirrors(const DownloadSpec& spec) {
    if (!hasMirrors(spec.mirrors))
        return {};
    if (!shape(spec.mirrors) || !httpUrl(spec.url))
        return "Choose at most 16 distinct HTTP(S) alternative mirrors and a valid expected file size.";
    if (spec.kind != TransferKind::Http || spec.httpRequest.method != HttpMethod::Get ||
        requiresOriginAuthentication(spec) || !spec.referrer.empty())
        return "Mirrors require an anonymous standalone HTTP(S) GET file request, without source headers or "
               "login.";
    if (spec.expectedSha256.empty())
        return "A declared SHA-256 is required to verify mirror file identity.";
    if (spec.maxStoredBytes > 0 && spec.mirrors.expectedBytes > spec.maxStoredBytes)
        return "The declared mirror file exceeds this task's stored-byte limit.";
    for (const auto& url : spec.mirrors.urls) {
        if (url == spec.url)
            return "Do not repeat the primary URL in alternative mirrors.";
        if (spec.url.starts_with("https://") && !url.starts_with("https://"))
            return "HTTPS mirror tasks cannot downgrade to HTTP alternatives.";
    }
    return {};
}
std::string formatMirrorUrls(const std::vector<std::string>& urls) {
    MirrorOptions options;
    options.urls = urls;
    if (!shape(options))
        throw std::invalid_argument("Invalid mirror URL list.");
    std::string result;
    for (const auto& url : urls) {
        if (!result.empty())
            result += '\n';
        result += url;
    }
    return result;
}
std::vector<std::string> parseMirrorUrls(const std::string& text) {
    if (text.size() > maxMirrorConfigurationBytes)
        throw std::invalid_argument("Mirror URL list exceeds its bound.");
    std::vector<std::string> urls;
    std::size_t position = 0;
    while (position < text.size()) {
        const auto end = text.find('\n', position);
        auto line = text.substr(position, end == text.npos ? text.npos : end - position);
        if (line.ends_with('\r'))
            line.pop_back();
        const auto first = line.find_first_not_of(" \t");
        if (first != line.npos) {
            line = line.substr(first, line.find_last_not_of(" \t") - first + 1);
            urls.push_back(std::move(line));
            if (urls.size() > maxAlternativeMirrors)
                throw std::invalid_argument("At most 16 alternative mirrors are supported.");
        }
        if (end == text.npos)
            break;
        position = end + 1;
    }
    (void)formatMirrorUrls(urls);
    return urls;
}
std::string encodeMirrors(const MirrorOptions& options) {
    if (!shape(options))
        throw std::invalid_argument("Invalid mirror configuration.");
    return hasMirrors(options) ? std::to_string(options.expectedBytes) + "\n" + formatMirrorUrls(options.urls)
                               : std::string{};
}
MirrorOptions decodeMirrors(const std::string& text) {
    if (text.empty())
        return {};
    if (text.size() > maxMirrorConfigurationBytes)
        throw std::invalid_argument("Saved mirror configuration exceeds its bound.");
    const auto end = text.find('\n');
    if (end == text.npos)
        throw std::invalid_argument("Invalid saved mirror size.");
    MirrorOptions result;
    const auto parsed = std::from_chars(text.data(), text.data() + end, result.expectedBytes);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + end)
        throw std::invalid_argument("Invalid saved mirror size.");
    result.urls = parseMirrorUrls(text.substr(end + 1));
    if (!shape(result) || !hasMirrors(result))
        throw std::invalid_argument("Invalid saved mirror configuration.");
    return result;
}
} // namespace maskpilot
