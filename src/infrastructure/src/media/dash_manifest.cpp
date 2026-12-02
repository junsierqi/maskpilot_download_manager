#include "dash_manifest.h"
#include <QDateTime>
#include <QRegularExpression>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <libxml/parser.h>
#include <libxml/tree.h>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>

namespace maskpilot::live {
namespace {
constexpr std::int64_t bound = 9007199254740991LL;
constexpr auto space = "urn:mpeg:dash:schema:mpd:2011";
std::string own(xmlChar* raw) {
    const std::unique_ptr<xmlChar, decltype(xmlFree)> value(raw, xmlFree);
    return value ? reinterpret_cast<const char*>(value.get()) : std::string{};
}
std::string attr(xmlNode* node, const char* name) {
    return node ? own(xmlGetNoNsProp(node, reinterpret_cast<const xmlChar*>(name))) : std::string{};
}
bool is(xmlNode* node, const char* name) {
    return node && node->type == XML_ELEMENT_NODE && node->ns && node->ns->href &&
           xmlStrEqual(node->name, reinterpret_cast<const xmlChar*>(name)) &&
           xmlStrEqual(node->ns->href, reinterpret_cast<const xmlChar*>(space));
}
xmlNode* child(xmlNode* parent, const char* name) {
    xmlNode* result = nullptr;
    for (auto* node = parent ? parent->children : nullptr; node; node = node->next)
        if (is(node, name)) {
            if (result)
                throw std::invalid_argument("Ambiguous DASH metadata elements.");
            result = node;
        }
    return result;
}
void tree(xmlNode* node, int depth, int& count) {
    if (depth > 64)
        throw std::invalid_argument("DASH XML exceeds its depth bound.");
    for (; node; node = node->next) {
        if (++count > 20000 || node->type == XML_ENTITY_REF_NODE)
            throw std::invalid_argument("DASH XML contains entities or excessive nodes.");
        if (is(node, "ContentProtection") || is(node, "PatchLocation") || is(node, "SegmentBase"))
            throw std::invalid_argument("Encrypted, patch or indexed DASH profiles are unsupported.");
        // XML_PARSE_COMPACT may use non-element storage for inline text. Only elements own attributes.
        if (node->type == XML_ELEMENT_NODE)
            for (auto* property = node->properties; property; property = property->next)
                if (property->ns && property->ns->href &&
                    xmlStrEqual(property->ns->href, BAD_CAST "http://www.w3.org/1999/xlink"))
                    throw std::invalid_argument("DASH external XML references are unsupported.");
        if (node->children)
            tree(node->children, depth + 1, count);
    }
}
std::int64_t integer(const std::string& value, std::int64_t minimum = 0) {
    std::int64_t number = 0;
    const auto result = std::from_chars(value.data(), value.data() + value.size(), number);
    if (result.ec != std::errc{} || result.ptr != value.data() + value.size() || number < minimum ||
        number > bound)
        throw std::invalid_argument("DASH integer is invalid or outside its bound.");
    return number;
}
std::int64_t add(std::int64_t a, std::int64_t b) {
    if (a < 0 || b < 0 || b > bound - a)
        throw std::invalid_argument("DASH timeline arithmetic exceeds its bound.");
    return a + b;
}
std::int64_t multiply(std::int64_t a, std::int64_t b) {
    if (a < 0 || b < 0 || (a && b > bound / a))
        throw std::invalid_argument("DASH timeline arithmetic exceeds its bound.");
    return a * b;
}
std::int64_t microseconds(long double value) {
    if (!std::isfinite(value) || std::abs(value) > bound)
        throw std::invalid_argument("DASH time exceeds its supported range.");
    return static_cast<std::int64_t>(std::llround(value));
}
std::int64_t duration(const std::string& value) {
    static const QRegularExpression pattern("^P(?:(\\d+(?:\\.\\d+)?)D)?(?:T(?:(\\d+(?:\\.\\d+)?)H)?"
                                            "(?:(\\d+(?:\\.\\d+)?)M)?(?:(\\d+(?:\\.\\d+)?)S)?)?$");
    const auto match = pattern.match(QString::fromUtf8(value));
    if (!match.hasMatch() || (match.captured(1).isEmpty() && match.captured(2).isEmpty() &&
                              match.captured(3).isEmpty() && match.captured(4).isEmpty()))
        throw std::invalid_argument("DASH duration requires a finite day/hour/minute/second value.");
    long double seconds = 0;
    const int multipliers[]{86400, 3600, 60, 1};
    for (int index = 0; index < 4; ++index)
        if (!match.captured(index + 1).isEmpty()) {
            bool valid = false;
            const auto n = match.captured(index + 1).toDouble(&valid);
            if (!valid || !std::isfinite(n))
                throw std::invalid_argument("DASH duration is invalid.");
            seconds += n * multipliers[index];
        }
    return microseconds(seconds * 1000000);
}
std::int64_t utc(const std::string& value) {
    const auto date = QDateTime::fromString(QString::fromUtf8(value), Qt::ISODateWithMs);
    if (!date.isValid() || date.timeSpec() == Qt::LocalTime || date.toMSecsSinceEpoch() < 0)
        throw std::invalid_argument("DASH requires a valid explicit UTC-offset clock.");
    return date.toMSecsSinceEpoch();
}
void completeAvailability(xmlNode* node) {
    const auto complete = attr(node, "availabilityTimeComplete"),
               offset = attr(node, "availabilityTimeOffset");
    if ((!complete.empty() && complete != "true") ||
        (!offset.empty() && QString::fromUtf8(offset).toDouble() != 0))
        throw std::invalid_argument("Low-latency partial DASH availability is unsupported.");
    if (!offset.empty()) {
        bool valid = false;
        if (QString::fromUtf8(offset).toDouble(&valid) != 0 || !valid)
            throw std::invalid_argument("DASH availability offset is invalid or unsupported.");
    }
}
QUrl baseAt(xmlNode* node, QUrl base, const QUrl& origin, const std::vector<MediaOriginAccess>& approved) {
    const auto declared =
        own(xmlGetNsProp(node, BAD_CAST "base", BAD_CAST "http://www.w3.org/XML/1998/namespace"));
    if (!declared.empty())
        base = resolve(origin, base, QString::fromUtf8(declared), approved);
    // BaseURL elements are alternatives. Select the first, without implicitly contacting another CDN.
    for (auto* entry = node->children; entry; entry = entry->next)
        if (is(entry, "BaseURL")) {
            completeAvailability(entry);
            for (auto* nested = entry->children; nested; nested = nested->next)
                if (nested->type == XML_ELEMENT_NODE)
                    throw std::invalid_argument("DASH BaseURL cannot contain nested markup.");
            const auto text = QString::fromUtf8(own(xmlNodeGetContent(entry))).trimmed();
            if (text.isEmpty() || text.size() > 8192)
                throw std::invalid_argument("DASH BaseURL is empty or exceeds its bound.");
            return resolve(origin, base, text, approved);
        }
    return base;
}
struct Address {
    bool list = false, present = false;
    std::map<std::string, std::string> attributes;
    xmlNode *timeline = nullptr, *initialization = nullptr;
    std::vector<xmlNode*> urls;
};
Address addressAt(xmlNode* node, Address inherited) {
    auto* definition = child(node, "SegmentTemplate");
    auto* list = child(node, "SegmentList");
    if (definition && list)
        throw std::invalid_argument("DASH addressing is ambiguous.");
    if (!definition && !list)
        return inherited;
    definition = definition ? definition : list;
    if (inherited.present && inherited.list != (list != nullptr))
        inherited = {};
    inherited.present = true;
    inherited.list = list != nullptr;
    completeAvailability(definition);
    for (const auto* key : {"timescale", "duration", "startNumber", "endNumber", "presentationTimeOffset",
                            "media", "initialization", "eptDelta"}) {
        const auto value = attr(definition, key);
        if (!value.empty())
            inherited.attributes[key] = value;
    }
    if (auto* timeline = child(definition, "SegmentTimeline"))
        inherited.timeline = timeline;
    if (auto* initialization = child(definition, "Initialization"))
        inherited.initialization = initialization;
    std::vector<xmlNode*> urls;
    for (auto* entry = definition->children; entry; entry = entry->next)
        if (is(entry, "SegmentURL")) {
            if (urls.size() >= 8192)
                throw std::invalid_argument("DASH segment list exceeds 8192 entries.");
            urls.push_back(entry);
        }
    if (!urls.empty())
        inherited.urls = std::move(urls);
    return inherited;
}
std::optional<ByteRange> range(const std::string& text) {
    if (text.empty())
        return {};
    const auto dash = text.find('-');
    if (dash == text.npos)
        throw std::invalid_argument("DASH byte range requires two explicit offsets.");
    const auto start = integer(text.substr(0, dash)), end = integer(text.substr(dash + 1));
    if (end < start || end - start >= 32 * 1024 * 1024)
        throw std::invalid_argument("DASH byte range is invalid or exceeds 32 MiB.");
    return ByteRange{start, end - start + 1};
}
std::string expand(const std::string& pattern, const std::string& identity, std::int64_t bandwidth,
                   std::int64_t number, std::int64_t time) {
    if (pattern.empty() || pattern.size() > 8192)
        throw std::invalid_argument("DASH URL template is empty or exceeds its bound.");
    std::string result;
    for (std::size_t at = 0; at < pattern.size();) {
        if (pattern[at] != '$') {
            result += pattern[at++];
            continue;
        }
        if (at + 1 < pattern.size() && pattern[at + 1] == '$') {
            result += '$';
            at += 2;
            continue;
        }
        const auto end = pattern.find('$', at + 1);
        if (end == pattern.npos)
            throw std::invalid_argument("Unterminated DASH URL template variable.");
        auto token = pattern.substr(at + 1, end - at - 1);
        const auto format = token.find('%');
        int width = 0;
        if (format != token.npos) {
            const auto text = token.substr(format);
            if (text.size() < 4 || !text.starts_with("%0") || !text.ends_with('d'))
                throw std::invalid_argument("Unsupported DASH template numeric format.");
            const auto padding = integer(text.substr(2, text.size() - 3), 1);
            if (padding > 20)
                throw std::invalid_argument("DASH template padding exceeds its bound.");
            width = static_cast<int>(padding);
            token.resize(format);
        }
        std::string value;
        if (token == "RepresentationID" && !width)
            value = QUrl::toPercentEncoding(QString::fromUtf8(identity)).toStdString();
        else if (token == "Bandwidth")
            value = std::to_string(bandwidth);
        else if (token == "Number")
            value = std::to_string(number);
        else if (token == "Time")
            value = std::to_string(time);
        else
            throw std::invalid_argument("Unknown or invalid DASH URL template variable.");
        if (width > static_cast<int>(value.size()))
            value.insert(0, static_cast<std::size_t>(width) - value.size(), '0');
        result += value;
        if (result.size() > 8192)
            throw std::invalid_argument("Expanded DASH URL exceeds its bound.");
        at = end + 1;
    }
    return result;
}
struct Candidate {
    std::string id, codec;
    bool audio;
    std::int64_t bandwidth;
    QUrl base;
    Address address;
};
bool codec(const std::string& value, bool audio) {
    return audio
               ? (value.starts_with("mp4a.40.") || value == "opus")
               : (value.starts_with("avc1.") || value.starts_with("avc3.") || value.starts_with("hvc1.") ||
                  value.starts_with("hev1.") || value.starts_with("av01.") || value.starts_with("mp4v.20."));
}
DashTrack track(const Candidate& candidate, const QUrl& origin,
                const std::vector<MediaOriginAccess>& approved, bool dynamic, std::int64_t availableUs,
                std::int64_t periodDurationUs, std::int64_t depthUs, std::size_t& urlBytes) {
    const auto& definition = candidate.address;
    if (!definition.present)
        throw std::invalid_argument("DASH needs SegmentTemplate or SegmentList addressing.");
    const auto property = [&](const char* key, const std::string& fallback = {}) {
        const auto found = definition.attributes.find(key);
        return found == definition.attributes.end() ? fallback : found->second;
    };
    if (!property("eptDelta").empty() && integer(property("eptDelta")) != 0)
        throw std::invalid_argument("DASH editorial presentation offsets are unsupported.");
    DashTrack result;
    result.id = candidate.id;
    result.codec = candidate.codec;
    result.audio = candidate.audio;
    result.numbered = !definition.list && property("media").find("$Number") != std::string::npos;
    result.timescale = integer(property("timescale", "1"), 1);
    if (result.timescale > 1000000000)
        throw std::invalid_argument("DASH timescale exceeds its bound.");
    result.presentationOffset = integer(property("presentationTimeOffset", "0"));
    const auto startNumber = integer(property("startNumber", "1"), 1);
    const auto resolveUrl = [&](const std::string& reference) {
        if (reference.size() > 8192)
            throw std::invalid_argument("Expanded DASH metadata exceeds its URL bound.");
        const auto url = resolve(origin, candidate.base, QString::fromUtf8(reference), approved);
        const auto length = static_cast<std::size_t>(url.toEncoded().size());
        if (length > 8192 || (urlBytes += length) > 4 * 1024 * 1024)
            throw std::invalid_argument("Expanded DASH metadata exceeds its URL bound.");
        return url;
    };
    Source initialization;
    if (definition.list) {
        if (!definition.initialization || definition.urls.empty())
            throw std::invalid_argument("DASH segment list requires initialization and media entries.");
        initialization.url = resolveUrl(attr(definition.initialization, "sourceURL"));
        initialization.range = range(attr(definition.initialization, "range"));
    } else
        initialization.url = resolveUrl(expand(property("initialization"), candidate.id, candidate.bandwidth,
                                               startNumber, result.presentationOffset));
    result.initialization = std::make_shared<const Source>(std::move(initialization));
    const auto at = [&](std::int64_t time) {
        return microseconds((static_cast<long double>(time) - result.presentationOffset) * 1000000 /
                            result.timescale);
    };
    const auto lowUs = dynamic && depthUs >= 0 ? std::max<std::int64_t>(0, availableUs - depthUs) : 0;
    const auto highUs = dynamic
                            ? std::min(availableUs, periodDurationUs >= 0 ? periodDurationUs : availableUs)
                            : periodDurationUs;
    const auto appendUnit = [&](std::int64_t index, std::int64_t time, std::int64_t length) {
        const auto end = add(time, length);
        const auto startUs = at(time), endUs = at(end);
        if (endUs <= lowUs || (dynamic && endUs > highUs) || (!dynamic && highUs >= 0 && startUs >= highUs))
            return;
        DashUnit unit;
        unit.number = add(startNumber, index);
        unit.startUs = startUs;
        unit.endUs = endUs;
        unit.duration = static_cast<double>(length) / result.timescale;
        if (unit.duration <= 0 || unit.duration > 172800 || unit.endUs <= unit.startUs)
            throw std::invalid_argument("DASH segment duration is invalid.");
        if (definition.list) {
            if (index >= static_cast<std::int64_t>(definition.urls.size()))
                throw std::invalid_argument("DASH list and timeline have different entry counts.");
            auto* entry = definition.urls[static_cast<std::size_t>(index)];
            unit.source.url = resolveUrl(attr(entry, "media"));
            unit.source.range = range(attr(entry, "mediaRange"));
            if (!attr(entry, "index").empty() || !attr(entry, "indexRange").empty())
                throw std::invalid_argument("Indexed DASH segment references are unsupported.");
        } else
            unit.source.url =
                resolveUrl(expand(property("media"), candidate.id, candidate.bandwidth, unit.number, time));
        result.units.push_back(std::move(unit));
        if (result.units.size() > 8192)
            throw std::invalid_argument("DASH window exceeds 8192 complete units per track.");
    };
    struct Expansion {
        std::int64_t index, time, length, first, last;
    };
    std::vector<Expansion> expansions;
    std::int64_t index = 0, nextTime = 0;
    const auto run = [&](std::int64_t time, std::int64_t length, std::int64_t count) {
        const auto next = add(time, multiply(length, count));
        auto first = std::int64_t{0}, last = count;
        if (dynamic) {
            const long double lowTick =
                static_cast<long double>(lowUs) * result.timescale / 1000000 + result.presentationOffset;
            const long double highTick =
                static_cast<long double>(highUs) * result.timescale / 1000000 + result.presentationOffset;
            first = static_cast<std::int64_t>(
                std::clamp(std::floor((lowTick - time) / length), 0.0L, static_cast<long double>(count)));
            last = static_cast<std::int64_t>(
                std::clamp(std::floor((highTick - time) / length), 0.0L, static_cast<long double>(count)));
            first = std::max(first, last - 8192);
        }
        if (last - first > 8192)
            throw std::invalid_argument("DASH static window exceeds its segment bound.");
        if (last > first)
            expansions.push_back({index, time, length, first, last});
        index = add(index, count);
        nextTime = next;
    };
    if (definition.timeline) {
        bool first = true;
        for (auto* entry = definition.timeline->children; entry; entry = entry->next) {
            if (!is(entry, "S"))
                continue;
            const auto declared = attr(entry, "t");
            const auto time = declared.empty() ? nextTime : integer(declared);
            const auto length = integer(attr(entry, "d"), 1);
            if (!first && time != nextTime)
                throw std::invalid_argument("DASH segment timeline contains a gap, overlap or rollback.");
            first = false;
            const auto repeated = attr(entry, "r");
            const auto repeat = repeated.empty() ? 0 : integer(repeated, -1);
            std::int64_t count = repeat + 1;
            if (repeat == -1) {
                auto* following = entry->next;
                while (following && !is(following, "S"))
                    following = following->next;
                if (following) {
                    const auto until = integer(attr(following, "t"));
                    if (until < time || (until - time) % length)
                        throw std::invalid_argument("DASH repeated timeline has an invalid boundary.");
                    count = (until - time) / length;
                } else if (definition.list)
                    count = static_cast<std::int64_t>(definition.urls.size()) - index;
                else if (highUs >= 0) {
                    const auto endTick = static_cast<long double>(highUs) * result.timescale / 1000000 +
                                         result.presentationOffset;
                    const auto value = (endTick - time) / length;
                    count =
                        static_cast<std::int64_t>(std::clamp(dynamic ? std::floor(value) : std::ceil(value),
                                                             0.0L, static_cast<long double>(bound)));
                } else
                    throw std::invalid_argument("Unbounded static DASH negative repeat.");
            }
            run(time, length, count);
        }
        if (first || (definition.list && index != static_cast<std::int64_t>(definition.urls.size())))
            throw std::invalid_argument("DASH timeline is empty or differs from its segment list.");
    } else {
        const auto length = integer(property("duration"), 1);
        std::int64_t count = 0;
        if (definition.list)
            count = static_cast<std::int64_t>(definition.urls.size());
        else if (highUs >= 0) {
            const auto value = static_cast<long double>(highUs) * result.timescale /
                               (1000000 * static_cast<long double>(length));
            count = static_cast<std::int64_t>(std::clamp(dynamic ? std::floor(value) : std::ceil(value), 0.0L,
                                                         static_cast<long double>(bound)));
        } else
            throw std::invalid_argument("DASH duration template requires a finite clock or period.");
        if (!property("endNumber").empty()) {
            const auto end = integer(property("endNumber"), startNumber);
            count = std::min(count, end - startNumber + 1);
        }
        run(result.presentationOffset, length, count);
    }
    const auto lastIndex = expansions.empty() ? 0 : add(expansions.back().index, expansions.back().last);
    const auto windowStart = dynamic ? std::max<std::int64_t>(0, lastIndex - 8192) : 0;
    for (const auto& expansion : expansions)
        for (auto repeat = std::max(expansion.first, windowStart - expansion.index); repeat < expansion.last;
             ++repeat)
            appendUnit(add(expansion.index, repeat), add(expansion.time, multiply(expansion.length, repeat)),
                       expansion.length);
    return result;
}
} // namespace

DashManifest parseDash(const QByteArray& bytes, const QUrl& origin, const QUrl& base,
                       const std::vector<MediaOriginAccess>& approved, std::int64_t nowMs,
                       const std::vector<std::string>& selected) {
    if (bytes.isEmpty() || bytes.size() > 1024 * 1024 || bytes.contains('\0') ||
        bytes.contains("<!DOCTYPE") || nowMs < 0)
        throw std::invalid_argument("DASH requires bounded UTF-8 XML without document types or entities.");
    const std::unique_ptr<xmlDoc, decltype(&xmlFreeDoc)> doc(
        xmlReadMemory(bytes.data(), static_cast<int>(bytes.size()), nullptr, "UTF-8",
                      XML_PARSE_NONET | XML_PARSE_NOERROR | XML_PARSE_NOWARNING | XML_PARSE_COMPACT),
        xmlFreeDoc);
    if (!doc || doc->intSubset || doc->extSubset)
        throw std::invalid_argument("DASH XML is malformed or contains a document type.");
    auto* root = xmlDocGetRootElement(doc.get());
    int nodes = 0;
    tree(root, 0, nodes);
    if (!is(root, "MPD"))
        throw std::invalid_argument("Expected a DASH MPD namespace.");
    auto* period = child(root, "Period");
    if (!period)
        throw std::invalid_argument("DASH needs one stable Period.");
    DashManifest result;
    const auto type = attr(root, "type");
    if (!type.empty() && type != "dynamic" && type != "static")
        throw std::invalid_argument("Invalid DASH presentation type.");
    result.dynamic = type == "dynamic";
    result.ended = !result.dynamic;
    result.period = attr(period, "id");
    if (result.period.size() > 256)
        throw std::invalid_argument("DASH period identity exceeds its bound.");
    if (!attr(period, "start").empty())
        result.periodStartUs = duration(attr(period, "start"));
    std::int64_t periodDuration = -1, available = -1, depth = -1;
    if (!attr(period, "duration").empty())
        periodDuration = duration(attr(period, "duration"));
    else if (!attr(root, "mediaPresentationDuration").empty()) {
        const auto total = duration(attr(root, "mediaPresentationDuration"));
        if (total < result.periodStartUs)
            throw std::invalid_argument("DASH period starts after its presentation ends.");
        periodDuration = total - result.periodStartUs;
    }
    if (!attr(root, "publishTime").empty())
        result.publishTimeMs = utc(attr(root, "publishTime"));
    if (!attr(root, "minimumUpdatePeriod").empty())
        result.refreshMilliseconds = static_cast<int>(
            std::clamp<std::int64_t>(duration(attr(root, "minimumUpdatePeriod")) / 1000, 250, 30000));
    if (!attr(root, "timeShiftBufferDepth").empty())
        depth = duration(attr(root, "timeShiftBufferDepth"));
    if (result.dynamic) {
        result.availabilityStartMs = utc(attr(root, "availabilityStartTime"));
        available = microseconds((static_cast<long double>(nowMs) - result.availabilityStartMs) * 1000 -
                                 result.periodStartUs);
        if (periodDuration >= 0 && available >= periodDuration)
            result.ended = true;
    }
    const auto rootBase = baseAt(root, base, origin, approved);
    const auto periodBase = baseAt(period, rootBase, origin, approved);
    const auto periodAddress = addressAt(period, {});
    std::vector<Candidate> candidates;
    std::set<std::string> identities;
    bool video = false, audio = false;
    int representations = 0;
    for (auto* adaptation = period->children; adaptation; adaptation = adaptation->next) {
        if (!is(adaptation, "AdaptationSet"))
            continue;
        const auto adaptationBase = baseAt(adaptation, periodBase, origin, approved);
        const auto adaptationAddress = addressAt(adaptation, periodAddress);
        for (auto* rep = adaptation->children; rep; rep = rep->next) {
            if (!is(rep, "Representation"))
                continue;
            if (++representations > 128)
                throw std::invalid_argument("DASH exceeds 128 representations.");
            const auto inherited = [&](const char* key) {
                const auto value = attr(rep, key);
                return value.empty() ? attr(adaptation, key) : value;
            };
            const auto mime = inherited("mimeType"), content = inherited("contentType");
            const bool isAudio = content == "audio" || mime.starts_with("audio/");
            const bool isVideo = content == "video" || mime.starts_with("video/");
            if (isAudio == isVideo)
                continue;
            audio |= isAudio;
            video |= isVideo;
            const auto identity = attr(rep, "id"), declaredCodec = inherited("codecs");
            if (identity.empty() || identity.size() > 256 || !identities.insert(identity).second)
                throw std::invalid_argument(
                    "DASH representation identities are missing, duplicate or excessive.");
            if ((mime != "audio/mp4" && mime != "video/mp4") || !codec(declaredCodec, isAudio))
                continue;
            const auto bandwidth = attr(rep, "bandwidth");
            candidates.push_back(
                {identity, declaredCodec, isAudio, bandwidth.empty() ? 0 : integer(bandwidth),
                 baseAt(rep, adaptationBase, origin, approved), addressAt(rep, adaptationAddress)});
        }
    }
    std::size_t urlBytes = 0;
    for (int index = 0; index < (video && audio ? 2 : 1); ++index) {
        const bool wantAudio = !video || index == 1;
        const Candidate* chosen = nullptr;
        for (const auto& candidate : candidates)
            if (candidate.audio == wantAudio &&
                (selected.empty() || (static_cast<std::size_t>(index) < selected.size() &&
                                      candidate.id == selected[static_cast<std::size_t>(index)])) &&
                (!chosen || candidate.bandwidth > chosen->bandwidth))
                chosen = &candidate;
        if (!chosen)
            throw std::invalid_argument("DASH lacks a supported stable MP4 audio/video representation.");
        result.tracks.push_back(
            track(*chosen, origin, approved, result.dynamic, available, periodDuration, depth, urlBytes));
    }
    return result;
}
} // namespace maskpilot::live
