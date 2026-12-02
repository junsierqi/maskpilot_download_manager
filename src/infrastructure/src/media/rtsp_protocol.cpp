#include "rtsp_protocol.h"
#include "rtmp_protocol.h"
#include "stream_session.h"
#include <QMap>
#include <QRegularExpression>
#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <deque>
#include <limits>
#include <stdexcept>
namespace maskpilot::rtsp {
namespace {
using rtmp::number;
[[noreturn]] void invalid() {
    throw std::runtime_error("Unsupported or malformed RTSP media description, packet or clock.");
}
QByteArray base64(const QByteArray& s) {
    const auto b = QByteArray::fromBase64Encoding(s, QByteArray::AbortOnBase64DecodingErrors);
    if (!b || b.decoded.size() > 4096)
        invalid();
    return b.decoded;
}
int decimal(const QByteArray& s, int maximum) {
    bool ok = false;
    const auto n = s.toInt(&ok);
    if (!ok || n < 0 || n > maximum || QByteArray::number(n) != s)
        invalid();
    return n;
}
QMap<QByteArray, QByteArray> format(const QByteArray& s) {
    QMap<QByteArray, QByteArray> map;
    for (auto part : s.split(';')) {
        part = part.trimmed();
        if (part.isEmpty())
            continue;
        const auto at = part.indexOf('=');
        if (at < 1 || map.size() >= 32)
            invalid();
        const auto key = part.left(at).trimmed().toLower();
        if (map.contains(key))
            invalid();
        map[key] = part.mid(at + 1).trimmed();
    }
    return map;
}
void parameters(const Track& t) {
    if (t.sps.size() < 4 || t.sps.size() > 4096 || t.pps.isEmpty() || t.pps.size() > 4096 ||
        (number(t.sps, 0, 1) & 31) != 7 || (number(t.pps, 0, 1) & 31) != 8)
        invalid();
}
QByteArray avcConfiguration(const Track& t) {
    parameters(t);
    return QByteArray(1, 1) + t.sps.mid(1, 3) + QByteArray::fromHex("ffe1") + rtmp::integer(t.sps.size(), 2) +
           t.sps + QByteArray(1, 1) + rtmp::integer(t.pps.size(), 2) + t.pps;
}
} // namespace
QUrl resolve(const QUrl& origin, const QUrl& base, const QByteArray& reference) {
    if (reference.size() > 8192 || reference.contains('\0'))
        invalid();
    const auto value = QString::fromUtf8(reference);
    if (value.toUtf8() != reference || std::any_of(value.begin(), value.end(), [](QChar c) {
            return c.unicode() < 32 || c.unicode() == 127;
        }))
        invalid();
    auto result = base.resolved(QUrl(value, QUrl::StrictMode));
    const auto port = [](const QUrl& u) { return u.port(u.scheme() == "rtsps" ? 322 : 554); };
    if (!result.isValid() || result.host().isEmpty() || result.scheme() != origin.scheme() ||
        result.host().compare(origin.host(), Qt::CaseInsensitive) || port(result) != port(origin) ||
        !result.userInfo().isEmpty() || result.hasFragment() || result.toEncoded().size() > 8192)
        invalid();
    for (const auto& text : {result.path(QUrl::FullyDecoded), result.query(QUrl::FullyDecoded)})
        if (std::any_of(text.begin(), text.end(),
                        [](QChar c) { return c.unicode() < 32 || c.unicode() == 127; }))
            invalid();
    return result;
}
Description describe(const QByteArray& bytes, const QUrl& source, const QByteArray& contentBase) {
    if (bytes.isEmpty() || bytes.size() > 256 * 1024 || bytes.contains('\0'))
        invalid();
    if (QString::fromUtf8(bytes).toUtf8() != bytes)
        invalid();
    auto base = source;
    if (!contentBase.isEmpty())
        base = resolve(source, source, contentBase);
    else {
        auto path = base.path();
        if (!path.endsWith('/'))
            base.setPath(path + '/');
    }
    struct Raw {
        QByteArray kind, control, rtpmap, fmtp;
        unsigned payload = 0;
        bool controlSeen = false;
    };
    std::vector<Raw> raw;
    Raw* current = nullptr;
    QByteArray aggregate;
    bool aggregateSeen = false, version = false;
    const auto lines = bytes.split('\n');
    if (lines.size() > 256)
        invalid();
    for (auto line : lines) {
        if (line.endsWith('\r'))
            line.chop(1);
        if (line.isEmpty())
            continue;
        if (line.size() > 8192 || line.size() < 2 || line[1] != '=' ||
            std::any_of(line.begin(), line.end(),
                        [](unsigned char c) { return (c < 32 && c != '\t') || c == 127; }))
            invalid();
        if (line.startsWith("v=")) {
            if (version || line != "v=0")
                invalid();
            version = true;
        }
        if (line.startsWith("m=")) {
            const auto parts = line.mid(2).simplified().split(' ');
            if (parts.size() >= 3 && parts[2].startsWith("RTP/SAVP"))
                throw std::runtime_error(
                    "This RTSP source requires SRTP media encryption, which is unsupported.");
            if (parts.size() != 4 || raw.size() >= 2 || (parts[0] != "audio" && parts[0] != "video") ||
                parts[2] != "RTP/AVP")
                invalid();
            (void)decimal(parts[1], 65535);
            const auto pt = decimal(parts[3], 127);
            raw.push_back({parts[0], {}, {}, {}, static_cast<unsigned>(pt)});
            current = &raw.back();
            continue;
        }
        if (line.startsWith("a=control:")) {
            if (current) {
                if (current->controlSeen)
                    invalid();
                current->control = line.mid(10);
                current->controlSeen = true;
            } else {
                if (aggregateSeen)
                    invalid();
                aggregate = line.mid(10);
                aggregateSeen = true;
            }
            continue;
        }
        if (line.startsWith("a=crypto:") || line.startsWith("a=key-mgmt:") || line.startsWith("k="))
            invalid();
        for (const auto& prefix : {QByteArray("a=rtpmap:"), QByteArray("a=fmtp:")})
            if (line.startsWith(prefix)) {
                if (!current)
                    invalid();
                const auto at = line.indexOf(' ', prefix.size());
                if (at < 0 || static_cast<unsigned>(decimal(line.mid(prefix.size(), at - prefix.size()),
                                                            127)) != current->payload)
                    invalid();
                auto& target = prefix == "a=rtpmap:" ? current->rtpmap : current->fmtp;
                if (!target.isEmpty())
                    invalid();
                target = line.mid(at + 1).trimmed();
            }
    }
    if (!version || raw.empty())
        invalid();
    Description d;
    d.aggregate = (!aggregateSeen || aggregate == "*") ? source : resolve(source, base, aggregate);
    bool video = false, audio = false;
    for (const auto& r : raw) {
        if (!r.controlSeen || r.control.isEmpty() || r.control == "*")
            invalid();
        Track t;
        t.payload = r.payload;
        t.channel = static_cast<unsigned>(d.tracks.size() * 2);
        t.control = resolve(source, base, r.control);
        const auto mapping = r.rtpmap.toUpper().split('/');
        const auto opts = format(r.fmtp);
        if (r.kind == "video") {
            if (video || mapping.size() != 2 || mapping[0] != "H264" || mapping[1] != "90000")
                invalid();
            video = true;
            t.codec = Codec::Avc;
            t.frequency = 90000;
            if (opts.contains("packetization-mode") && opts["packetization-mode"] != "0" &&
                opts["packetization-mode"] != "1")
                invalid();
            if (opts.contains("sprop-interleaving-depth") || opts.contains("sprop-deint-buf-req"))
                invalid();
            const auto props = opts.value("sprop-parameter-sets").split(',');
            if (props.size() != 2)
                invalid();
            t.sps = base64(props[0]);
            t.pps = base64(props[1]);
            t.configuration = avcConfiguration(t);
        } else {
            if (audio)
                invalid();
            audio = true;
            QByteArray encoding;
            int clock = 8000, channels = 1;
            if (mapping.size() >= 2) {
                encoding = mapping[0];
                clock = decimal(mapping[1], 192000);
                if (mapping.size() == 3)
                    channels = decimal(mapping[2], 8);
                else if (mapping.size() != 2)
                    invalid();
            } else if (r.rtpmap.isEmpty() && (r.payload == 0 || r.payload == 8))
                encoding = r.payload == 0 ? "PCMU" : "PCMA";
            else
                invalid();
            if (encoding == "PCMA" || encoding == "PCMU") {
                if (clock != 8000 || channels != 1)
                    invalid();
                t.codec = encoding == "PCMA" ? Codec::PcmA : Codec::PcmU;
                t.frequency = 8000;
            } else if (encoding == "MPEG4-GENERIC") {
                if (opts.value("mode").toUpper() != "AAC-HBR" || opts.value("sizelength") != "13" ||
                    opts.value("indexlength") != "3" || opts.value("indexdeltalength") != "3")
                    invalid();
                for (auto key : {"ctsdeltalength", "dtsdeltalength", "randomaccessindication",
                                 "streamstateindication", "auxiliarydatasizelength"})
                    if (opts.contains(key) && opts[key] != "0")
                        invalid();
                if (opts.contains("constantduration") && opts["constantduration"] != "1024")
                    invalid();
                const auto config = opts.value("config");
                if ((config.size() != 4 && config.size() != 10) ||
                    QByteArray::fromHex(config).toHex() != config.toLower())
                    invalid();
                t.configuration = QByteArray::fromHex(config);
                if (t.configuration.size() == 5 && t.configuration.mid(2) != QByteArray::fromHex("56e500"))
                    invalid();
                const auto bits = number(t.configuration, 0, 2);
                static constexpr int rates[]{96000, 88200, 64000, 48000, 44100, 32000, 24000,
                                             22050, 16000, 12000, 11025, 8000,  7350};
                const auto rate = (bits >> 7) & 15, channel = (bits >> 3) & 15;
                if ((bits >> 11) != 2 || rate >= 13 || rates[rate] != clock || channel < 1 || channel > 7 ||
                    channel != static_cast<unsigned>(channels) || (bits & 7))
                    invalid();
                t.codec = Codec::Aac;
                t.frequency = clock;
            } else
                invalid();
        }
        if (std::any_of(d.tracks.begin(), d.tracks.end(),
                        [&](const Track& x) { return x.control == t.control; }))
            invalid();
        d.tracks.push_back(std::move(t));
    }
    return d;
}
void playClocks(Description& d, const QByteArray& value, const QUrl& source) {
    if (value.isEmpty())
        return;
    if (value.size() > 16384)
        invalid();
    std::vector<bool> seen(d.tracks.size());
    for (const auto& part : value.split(',')) {
        const auto opts = format(part);
        if (!opts.contains("url") || !opts.contains("rtptime"))
            continue;
        const auto url = resolve(source, d.aggregate, opts["url"]);
        bool ok = false;
        const auto stamp = opts["rtptime"].toULongLong(&ok);
        if (!ok || stamp > 0xffffffffULL)
            invalid();
        auto i =
            std::find_if(d.tracks.begin(), d.tracks.end(), [&](const auto& t) { return t.control == url; });
        if (i == d.tracks.end())
            invalid();
        const auto index = static_cast<std::size_t>(i - d.tracks.begin());
        if (seen[index])
            invalid();
        seen[index] = true;
        i->playClock = static_cast<std::uint32_t>(stamp);
    }
}

struct Assembly::Impl {
    struct State {
        Track track;
        std::optional<std::uint32_t> ssrc, firstStamp, lastStamp;
        std::optional<std::uint16_t> sequence;
        std::optional<std::pair<std::uint32_t, std::int64_t>> report;
        std::uint64_t ticks = 0;
        std::int64_t offset = 0, lastAudio = -1;
        bool configuration = false, payload = false, bye = false;
        QByteArray access, nal;
        std::optional<std::uint32_t> accessStamp;
        bool vcl = false, keyframe = false;
    };
    struct Pending {
        std::size_t track;
        std::uint32_t stamp;
        bool marker;
        QByteArray bytes;
    };
    std::vector<State> states;
    std::deque<Pending> pending;
    std::size_t pendingBytes = 0;
    std::function<bool(const QByteArray&, bool)> sink;
    bool ready = false;
    const std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
    Impl(std::vector<Track> tracks, std::function<bool(const QByteArray&, bool)> output)
        : sink(std::move(output)) {
        if (tracks.empty() || tracks.size() > 2)
            invalid();
        unsigned flags = 0;
        for (auto& t : tracks) {
            flags |= t.codec == Codec::Avc ? 1 : 4;
            State state;
            state.track = std::move(t);
            states.push_back(std::move(state));
        }
        put(QByteArray::fromHex("464c5601") + char(flags) + QByteArray::fromHex("0000000900000000"), false);
    }
    void put(const QByteArray& b, bool payload) {
        if (!sink(b, payload))
            throw live::StreamBoundary{};
    }
    void tag(State& s, const QByteArray& body, std::int64_t time, bool payload) {
        if (time < 0 || time > 172800000)
            invalid();
        put(rtmp::flvTag({0, 0, s.track.codec == Codec::Avc ? 9u : 8u, body},
                         static_cast<std::uint32_t>(time)),
            payload);
        if (payload)
            s.payload = true;
    }
    void configuration(State& s, std::int64_t time) {
        if (s.configuration)
            return;
        if (s.track.codec == Codec::Avc)
            tag(s, QByteArray::fromHex("1700000000") + s.track.configuration, time, false);
        else if (s.track.codec == Codec::Aac)
            tag(s, QByteArray::fromHex("af00") + s.track.configuration, time, false);
        s.configuration = true;
    }
    std::int64_t time(State& s, std::uint32_t stamp) {
        const auto delta = std::bit_cast<std::int32_t>(stamp - *s.lastStamp);
        if (delta < 0 || delta > 10 * s.track.frequency)
            invalid();
        s.ticks += static_cast<std::uint32_t>(delta);
        s.lastStamp = stamp;
        if (s.ticks > static_cast<std::uint64_t>(s.track.frequency) * 172800)
            invalid();
        return s.offset + static_cast<std::int64_t>(s.ticks * 1000 / s.track.frequency);
    }
    void begin() {
        if (ready)
            return;
        if (pending.size() > 1024 || pendingBytes > 8 * 1024 * 1024 ||
            std::chrono::steady_clock::now() - started > std::chrono::seconds(10))
            throw std::runtime_error(
                "RTSP source did not provide complete track clocks within the recording bound.");
        if (std::any_of(states.begin(), states.end(), [](const auto& s) { return !s.firstStamp; }))
            return;
        bool info = std::all_of(states.begin(), states.end(),
                                [](const auto& s) { return s.track.playClock.has_value(); });
        if (info)
            for (const auto& s : states) {
                const auto d = std::bit_cast<std::int32_t>(*s.firstStamp - *s.track.playClock);
                if (d < 0 || d > 10 * s.track.frequency)
                    info = false;
            }
        std::vector<std::int64_t> starts;
        for (const auto& s : states) {
            if (info)
                starts.push_back(static_cast<std::int64_t>(
                                     std::bit_cast<std::int32_t>(*s.firstStamp - *s.track.playClock)) *
                                 1000 / s.track.frequency);
            else if (states.size() == 1)
                starts.push_back(0);
            else {
                if (!s.report)
                    return;
                const auto delta = std::bit_cast<std::int32_t>(*s.firstStamp - s.report->first);
                if (std::abs(static_cast<std::int64_t>(delta)) > 10LL * s.track.frequency)
                    invalid();
                starts.push_back(s.report->second +
                                 static_cast<std::int64_t>(delta) * 1000 / s.track.frequency);
            }
        }
        const auto [low, high] = std::minmax_element(starts.begin(), starts.end());
        if (*high - *low > 10000)
            invalid();
        for (std::size_t i = 0; i < states.size(); ++i) {
            states[i].offset = starts[i] - *low;
            states[i].lastStamp = states[i].firstStamp;
        }
        ready = true;
        while (!pending.empty()) {
            auto item = std::move(pending.front());
            pending.pop_front();
            pendingBytes -= item.bytes.size();
            consume(item);
        }
    }
    void nal(State& s, const QByteArray& n) {
        if (n.isEmpty() || n.size() > 8 * 1024 * 1024 || (number(n, 0, 1) & 0x80))
            invalid();
        const auto kind = number(n, 0, 1) & 31;
        if (!kind || kind > 23)
            invalid();
        if (kind == 7 && n != s.track.sps)
            throw std::runtime_error("RTSP AVC initialization changed during recording.");
        if (kind == 8 && n != s.track.pps)
            throw std::runtime_error("RTSP AVC initialization changed during recording.");
        s.vcl |= kind >= 1 && kind <= 5;
        s.keyframe |= kind == 5;
        if (s.access.size() + n.size() + 4 > 8 * 1024 * 1024)
            invalid();
        s.access += rtmp::integer(n.size()) + n;
    }
    void video(State& s, const Pending& packet, std::int64_t at) {
        if (s.accessStamp && *s.accessStamp != packet.stamp) {
            if (s.vcl || !s.nal.isEmpty())
                throw std::runtime_error("RTSP AVC access unit lost its final marker.");
            s.access.clear();
            s.accessStamp.reset();
        }
        s.accessStamp = packet.stamp;
        const auto& b = packet.bytes;
        if (b.isEmpty())
            invalid();
        const auto type = number(b, 0, 1) & 31;
        if (number(b, 0, 1) & 0x80)
            invalid();
        if (type >= 1 && type <= 23) {
            if (!s.nal.isEmpty())
                invalid();
            nal(s, b);
        } else if (type == 24) {
            if (!s.nal.isEmpty())
                invalid();
            qsizetype p = 1;
            while (p < b.size()) {
                const auto n = number(b, p, 2);
                p += 2;
                if (!n || n > b.size() - p)
                    invalid();
                nal(s, b.mid(p, n));
                p += n;
            }
        } else if (type == 28) {
            if (b.size() < 3)
                invalid();
            const auto h = number(b, 1, 1);
            const bool start = h & 0x80, end = h & 0x40;
            const auto kind = h & 31;
            if (!kind || kind > 23 || (h & 0x20) || (start && end))
                invalid();
            const char header = static_cast<char>((number(b, 0, 1) & 0xe0) | kind);
            if (start) {
                if (!s.nal.isEmpty())
                    invalid();
                s.nal = QByteArray(1, header);
            } else if (s.nal.isEmpty() || s.nal[0] != header)
                invalid();
            if (s.nal.size() + b.size() - 2 > 8 * 1024 * 1024)
                invalid();
            s.nal += b.mid(2);
            if (end) {
                nal(s, s.nal);
                s.nal.clear();
            }
        } else
            invalid();
        if (packet.marker) {
            if (!s.nal.isEmpty())
                invalid();
            if (s.vcl && (s.payload || s.keyframe)) {
                configuration(s, at);
                tag(s, QByteArray(1, s.keyframe ? 0x17 : 0x27) + QByteArray::fromHex("01000000") + s.access,
                    at, true);
            }
            s.access.clear();
            s.accessStamp.reset();
            s.vcl = s.keyframe = false;
        }
    }
    void audio(State& s, const Pending& packet, std::int64_t at) {
        const auto& b = packet.bytes;
        if (s.track.codec == Codec::Aac) {
            if (b.size() < 4)
                invalid();
            const auto bits = number(b, 0, 2);
            if (!bits || bits % 16 || bits > 4096)
                invalid();
            const auto count = bits / 16;
            const qsizetype header = 2 + bits / 8;
            if (header > b.size())
                invalid();
            qsizetype pos = header;
            for (unsigned i = 0; i < count; ++i) {
                const auto h = number(b, 2 + 2 * i, 2), n = h >> 3;
                if ((h & 7) || !n || n > b.size() - pos)
                    invalid();
                const auto time = at + static_cast<std::int64_t>(i) * 1024 * 1000 / s.track.frequency;
                if (time <= s.lastAudio)
                    invalid();
                configuration(s, time);
                tag(s, QByteArray::fromHex("af01") + b.mid(pos, n), time, true);
                s.lastAudio = time;
                pos += n;
            }
            if (pos != b.size())
                invalid();
        } else {
            if (b.isEmpty() || b.size() > 8192 || at <= s.lastAudio)
                invalid();
            tag(s,
                QByteArray(1,
                           s.track.codec == Codec::PcmA ? static_cast<char>(0x82) : static_cast<char>(0x72)) +
                    b,
                at, true);
            s.lastAudio = at;
        }
    }
    void consume(const Pending& p) {
        auto& s = states[p.track];
        const auto at = time(s, p.stamp);
        if (s.track.codec == Codec::Avc)
            video(s, p, at);
        else
            audio(s, p, at);
    }
    void rtp(std::size_t index, const QByteArray& b) {
        auto& s = states[index];
        if (s.bye || b.size() < 12 || number(b, 0, 1) >> 6 != 2 || (number(b, 1, 1) & 127) != s.track.payload)
            invalid();
        const auto first = number(b, 0, 1);
        qsizetype at = 12 + 4 * (first & 15);
        if (at > b.size())
            invalid();
        if (first & 0x10) {
            if (b.size() - at < 4)
                invalid();
            const auto n = number(b, at + 2, 2);
            at += 4 + 4 * n;
            if (at > b.size())
                invalid();
        }
        auto end = b.size();
        if (first & 0x20) {
            const auto n = number(b, end - 1, 1);
            if (!n || n > end - at)
                invalid();
            end -= n;
        }
        if (at >= end)
            invalid();
        const auto seq = static_cast<std::uint16_t>(number(b, 2, 2));
        if (s.sequence && seq != static_cast<std::uint16_t>(*s.sequence + 1))
            throw std::runtime_error(
                "RTSP RTP sequence skipped or repeated; no incomplete recording was published.");
        s.sequence = seq;
        const auto ssrc = number(b, 8);
        if (s.ssrc && *s.ssrc != ssrc)
            invalid();
        s.ssrc = ssrc;
        const auto stamp = number(b, 4);
        if (!s.firstStamp)
            s.firstStamp = stamp;
        Pending p{index, stamp, bool(number(b, 1, 1) & 128), b.mid(at, end - at)};
        if (ready)
            consume(p);
        else {
            pendingBytes += p.bytes.size();
            pending.push_back(std::move(p));
            begin();
        }
    }
    void rtcp(std::size_t index, const QByteArray& bytes) {
        auto& s = states[index];
        qsizetype at = 0;
        while (at < bytes.size()) {
            if (bytes.size() - at < 4 || number(bytes, at, 1) >> 6 != 2)
                invalid();
            const auto h = number(bytes, at, 1), type = number(bytes, at + 1, 1), count = h & 31;
            const qsizetype n = (number(bytes, at + 2, 2) + 1) * 4;
            if (n < 4 || n > bytes.size() - at)
                invalid();
            qsizetype content = n;
            if (h & 0x20) {
                const auto pad = number(bytes, at + n - 1, 1);
                if (at + n != bytes.size() || !pad || pad > n - 4)
                    invalid();
                content -= pad;
            }
            const auto b = bytes.mid(at, content);
            if (type == 200) {
                if (content != 28 + 24 * count)
                    invalid();
                const auto ssrc = number(b, 4);
                if (s.ssrc && *s.ssrc != ssrc)
                    invalid();
                const auto millis = static_cast<std::int64_t>(number(b, 8)) * 1000 +
                                    (static_cast<std::uint64_t>(number(b, 12)) * 1000 >> 32);
                if (s.report && ready) {
                    const auto delta = std::bit_cast<std::int32_t>(number(b, 16) - s.report->first);
                    const auto expected =
                        s.report->second + static_cast<std::int64_t>(delta) * 1000 / s.track.frequency;
                    if (std::abs(static_cast<std::int64_t>(millis) - expected) > 1000)
                        invalid();
                }
                s.ssrc = ssrc;
                s.report = std::pair{number(b, 16), static_cast<std::int64_t>(millis)};
            } else if (type == 201) {
                if (content != 8 + 24 * count)
                    invalid();
            } else if (type == 203) {
                if (!count || content < 4 + 4 * count)
                    invalid();
                for (unsigned i = 0; i < count; ++i)
                    if (s.ssrc && number(b, 4 + i * 4) == *s.ssrc)
                        s.bye = true;
                if (content > 4 + 4 * count) {
                    const auto length = number(b, 4 + 4 * count, 1);
                    if (length > content - (5 + 4 * count))
                        invalid();
                }
            } else if (type < 192 || type > 223)
                invalid();
            at += n;
        }
        begin();
    }
};
Assembly::Assembly(std::vector<Track> tracks, std::function<bool(const QByteArray&, bool)> sink)
    : impl_(std::make_unique<Impl>(std::move(tracks), std::move(sink))) {}
Assembly::~Assembly() = default;
void Assembly::packet(unsigned channel, const QByteArray& bytes) {
    if (bytes.isEmpty() || bytes.size() > 65535)
        invalid();
    for (std::size_t i = 0; i < impl_->states.size(); ++i) {
        const auto base = impl_->states[i].track.channel;
        if (channel == base) {
            impl_->rtp(i, bytes);
            return;
        }
        if (channel == base + 1) {
            impl_->rtcp(i, bytes);
            return;
        }
    }
    invalid();
}
bool Assembly::ended() const {
    return std::all_of(impl_->states.begin(), impl_->states.end(), [](const auto& s) { return s.bye; });
}
void Assembly::finish(bool naturalEnd) const {
    if (!impl_->ready ||
        std::any_of(impl_->states.begin(), impl_->states.end(), [](const auto& s) { return !s.payload; }))
        throw std::runtime_error("RTSP stopped before synchronized complete media for every selected track.");
    if (naturalEnd && std::any_of(impl_->states.begin(), impl_->states.end(),
                                  [](const auto& s) { return s.vcl || !s.nal.isEmpty(); }))
        throw std::runtime_error("RTSP source ended with an incomplete access unit.");
}
} // namespace maskpilot::rtsp
