#include "metalink_document.h"
#include <QFileInfo>
#include <QString>
#include <QUrl>
#include <algorithm>
#include <charconv>
#include <libxml/parser.h>
#include <libxml/tree.h>
#include <memory>
#include <set>
#include <stdexcept>
#ifdef _WIN32
#include <windows.h>
#endif

namespace maskpilot::metalink {
namespace {
constexpr auto version4 = "urn:ietf:params:xml:ns:metalink";
constexpr auto version3 = "http://www.metalinker.org/";
std::string text(xmlChar* raw) {
    std::unique_ptr<xmlChar, decltype(xmlFree)> value(raw, xmlFree);
    return value ? reinterpret_cast<const char*>(value.get()) : std::string{};
}
std::string attribute(xmlNode* node, const char* name) {
    return text(xmlGetNoNsProp(node, reinterpret_cast<const xmlChar*>(name)));
}
std::string content(xmlNode* node) {
    for (auto* child = node->children; child; child = child->next)
        if (child->type == XML_ELEMENT_NODE)
            throw std::invalid_argument("Metalink scalar metadata cannot contain nested markup.");
    return QString::fromUtf8(text(xmlNodeGetContent(node))).trimmed().toStdString();
}
bool element(xmlNode* node, const char* name, const std::string& space) {
    return node && node->type == XML_ELEMENT_NODE &&
           xmlStrEqual(node->name, reinterpret_cast<const xmlChar*>(name)) && node->ns && node->ns->href &&
           space == reinterpret_cast<const char*>(node->ns->href);
}
std::int64_t number(const std::string& value, std::int64_t maximum) {
    std::int64_t parsed = -1;
    const auto result = std::from_chars(value.data(), value.data() + value.size(), parsed);
    if (result.ec != std::errc{} || result.ptr != value.data() + value.size() || parsed < 0 ||
        parsed > maximum)
        throw std::invalid_argument("Metalink contains an invalid size or mirror priority.");
    return parsed;
}
void inspectTree(xmlNode* node, std::size_t& count, int depth = 0) {
    if (depth > 64)
        throw std::invalid_argument("Metalink XML exceeds its depth bound.");
    for (; node; node = node->next) {
        if (++count > 20000 || node->type == XML_ENTITY_REF_NODE)
            throw std::invalid_argument("Metalink XML contains entities or excessive nodes.");
        if (node->children)
            inspectTree(node->children, count, depth + 1);
    }
}
void directory(const std::filesystem::path& value) {
    for (auto path = std::filesystem::absolute(value).lexically_normal(); !path.empty();) {
        std::error_code error;
        const auto status = std::filesystem::symlink_status(path, error);
        if ((error && error != std::errc::no_such_file_or_directory) || std::filesystem::is_symlink(status) ||
            (std::filesystem::exists(status) && !std::filesystem::is_directory(status)))
            throw std::invalid_argument(
                "Choose a Metalink output root without linked or non-directory ancestors.");
#ifdef _WIN32
        const auto attributes = GetFileAttributesW(path.c_str());
        if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_REPARSE_POINT))
            throw std::invalid_argument("Metalink output paths cannot traverse reparse points.");
#endif
        const auto parent = path.parent_path();
        if (parent == path)
            break;
        path = parent;
    }
}
std::string resolved(xmlDoc* doc, xmlNode* node, const std::string& value, std::string_view sourceBase) {
    const auto declaredBase = text(xmlNodeGetBase(doc, node));
    auto base = QUrl(QString::fromUtf8(sourceBase.data(), static_cast<qsizetype>(sourceBase.size())),
                     QUrl::StrictMode);
    if (!declaredBase.empty())
        base = base.resolved(QUrl(QString::fromUtf8(declaredBase), QUrl::StrictMode));
    const auto url = base.resolved(QUrl(QString::fromUtf8(value), QUrl::StrictMode));
    if (!url.isValid() || url.isRelative() || !url.userInfo().isEmpty() || url.hasFragment())
        throw std::invalid_argument("Metalink contains an invalid or credential-bearing source URL.");
    if (url.scheme() != "http" && url.scheme() != "https")
        return {}; // Descriptive metaurl and unsupported transfer protocols grant no network access.
    return url.toEncoded(QUrl::FullyEncoded).toStdString();
}
} // namespace
void validateOutputRoot(const std::filesystem::path& root) {
    if (root.empty())
        throw std::invalid_argument("Choose a Metalink output directory.");
    directory(root);
}
std::vector<DownloadSpec> parse(std::string_view bytes, std::string_view base,
                                const MetalinkInspectionRequest& request) {
    if (bytes.empty() || bytes.size() > maxMetalinkBytes || request.directory.empty())
        throw std::invalid_argument("Choose a nonempty Metalink document up to 4 MiB and an output root.");
    // Refuse before invoking the XML parser: even local external DTD resolution grants no authority.
    if (bytes.find("<!DOCTYPE") != bytes.npos || bytes.find('\0') != bytes.npos)
        throw std::invalid_argument("Metalink requires UTF-8 XML without document types or entities.");
    directory(request.directory);
    const std::unique_ptr<xmlDoc, decltype(&xmlFreeDoc)> doc(
        xmlReadMemory(bytes.data(), static_cast<int>(bytes.size()), nullptr, "UTF-8",
                      XML_PARSE_NONET | XML_PARSE_NOERROR | XML_PARSE_NOWARNING | XML_PARSE_COMPACT),
        xmlFreeDoc);
    if (!doc || doc->intSubset || doc->extSubset)
        throw std::invalid_argument("Metalink XML is malformed or contains a forbidden document type.");
    std::size_t nodes = 0;
    auto* root = xmlDocGetRootElement(doc.get());
    inspectTree(root, nodes);
    const bool legacy = element(root, "metalink", version3);
    const std::string space = legacy ? version3 : version4;
    if (!element(root, "metalink", space) || (legacy && attribute(root, "version") != "3.0"))
        throw std::invalid_argument("Expected a Metalink v4 or v3 document namespace.");
    auto* parent = root;
    if (legacy) {
        parent = nullptr;
        for (auto* child = root->children; child; child = child->next)
            if (element(child, "files", space)) {
                if (parent)
                    throw std::invalid_argument("Metalink has ambiguous file containers.");
                parent = child;
            }
        if (!parent)
            throw std::invalid_argument("Metalink has no file container.");
    }
    std::vector<DownloadSpec> result;
    std::set<QString> names;
    for (auto* file = parent->children; file; file = file->next) {
        if (!element(file, "file", space))
            continue;
        if (result.size() >= maxMetalinkFiles)
            throw std::invalid_argument("Metalink exceeds 1000 files.");
        const auto name = attribute(file, "name");
        if (name.find('\\') != name.npos || !validateTorrentPath(name).empty())
            throw std::invalid_argument("Metalink contains an unsafe relative file name.");
        const auto normalized =
            QString::fromUtf8(name).normalized(QString::NormalizationForm_C).toCaseFolded();
        for (const auto& previous : names)
            if (previous == normalized || previous.startsWith(normalized + '/') ||
                normalized.startsWith(previous + '/'))
                throw std::invalid_argument("Metalink contains conflicting output paths.");
        names.insert(normalized);
        auto spec = request.defaults;
        spec.kind = TransferKind::Http;
        spec.httpRequest = {};
        spec.cookie.clear();
        spec.authorization.clear();
        spec.headers.clear();
        spec.referrer.clear();
        spec.originAuthenticationRequired = false;
        spec.mirrors = {};
        spec.url.clear();
        spec.expectedSha256.clear();
        spec.startPaused = true;
        spec.destination = std::filesystem::absolute(request.directory) /
                           std::filesystem::path(std::u8string(name.begin(), name.end()));
        directory(spec.destination.parent_path());
        std::error_code outputError;
        const auto output = std::filesystem::symlink_status(spec.destination, outputError);
        if ((outputError && outputError != std::errc::no_such_file_or_directory) ||
            std::filesystem::exists(output))
            throw std::invalid_argument("A Metalink destination already exists or cannot be inspected.");
        bool sawSize = false;
        std::size_t sourceCount = 0;
        std::vector<std::pair<int, std::string>> sources;
        std::function<void(xmlNode*, int)> metadata = [&](xmlNode* first, int depth) {
            for (auto* node = first; node; node = node->next) {
                if (element(node, "size", space) && depth == 0) {
                    if (sawSize)
                        throw std::invalid_argument("Metalink has conflicting size fields.");
                    sawSize = true;
                    spec.mirrors.expectedBytes = number(content(node), 9007199254740991LL);
                } else if (element(node, "hash", space) && depth <= 1) {
                    const auto type = attribute(node, "type");
                    if (type != "sha-256" && type != "sha256")
                        continue;
                    auto digest = content(node);
                    std::transform(digest.begin(), digest.end(), digest.begin(), [](unsigned char ch) {
                        return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch + ('a' - 'A'))
                                                      : static_cast<char>(ch);
                    });
                    if (!spec.expectedSha256.empty() && spec.expectedSha256 != digest)
                        throw std::invalid_argument("Metalink has conflicting SHA-256 hashes.");
                    spec.expectedSha256 = std::move(digest);
                } else if (element(node, "url", space) && depth <= 1) {
                    if (++sourceCount > maxAlternativeMirrors + 1)
                        throw std::invalid_argument("Metalink file exceeds 17 mirror sources.");
                    const auto url = resolved(doc.get(), node, content(node), base);
                    const auto priority = attribute(node, legacy ? "preference" : "priority");
                    const auto rank = priority.empty() ? (legacy ? 100 : 999999)
                                      : legacy         ? 100 - static_cast<int>(number(priority, 100))
                                                       : static_cast<int>(number(priority, 999999));
                    if (!legacy && !priority.empty() && rank == 0)
                        throw std::invalid_argument("Metalink priorities must be positive.");
                    if (!url.empty())
                        sources.emplace_back(rank, url);
                } else if (legacy && depth == 0 &&
                           (element(node, "verification", space) || element(node, "resources", space)))
                    metadata(node->children, depth + 1);
            }
        };
        metadata(file->children, 0);
        std::stable_sort(sources.begin(), sources.end(),
                         [](const auto& a, const auto& b) { return a.first < b.first; });
        const bool secure = std::any_of(sources.begin(), sources.end(), [](const auto& source) {
            return source.second.starts_with("https://");
        });
        std::set<std::string> unique;
        for (const auto& [rank, url] : sources) {
            (void)rank;
            if ((secure && !url.starts_with("https://")) || !unique.insert(url).second)
                continue;
            if (unique.size() == 1)
                spec.url = url;
            else
                spec.mirrors.urls.push_back(url);
        }
        if (unique.empty() || spec.expectedSha256.empty())
            throw std::invalid_argument(
                "Each Metalink file needs a SHA-256 hash and an eligible HTTP(S) source.");
        if (const auto error = validateSpec(spec); !error.empty())
            throw std::invalid_argument(error);
        result.push_back(std::move(spec));
    }
    if (result.empty())
        throw std::invalid_argument("Metalink contains no downloadable files.");
    return result;
}
} // namespace maskpilot::metalink
