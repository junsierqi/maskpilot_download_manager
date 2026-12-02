#include "rtsp_recording.h"
#include "rtsp_auth.h"
#include "rtsp_protocol.h"
#include "stream_session.h"
#include <QMap>
#include <QRegularExpression>
#include <algorithm>
#include <chrono>
#include <memory>
#include <stdexcept>
#include <thread>
namespace maskpilot::live {
namespace {
using Clock = std::chrono::steady_clock;
struct Response {
    int status = 0;
    QMap<QByteArray, QByteArray> headers;
    QList<QByteArray> challenges;
    QByteArray body;
};
struct Packet {
    unsigned channel;
    QByteArray bytes;
};
class RtspSession {
    const DownloadSpec& spec_;
    Recording& recording_;
    QUrl source_;
    rtsp::Authentication authentication_;
    StreamSession stream_;
    std::uint32_t sequence_ = 0;
    QByteArray session_;
    int timeout_ = 60;
    Clock::time_point lastMedia_ = Clock::now();
    std::unique_ptr<rtsp::Assembly> assembly_;
    std::vector<Packet> queued_;
    std::size_t queuedBytes_ = 0;
    [[noreturn]] static void invalid() {
        throw std::runtime_error("Invalid RTSP response, session or selected TCP transport.");
    }
    static QUrl source(const DownloadSpec& spec) {
        const QUrl u(QString::fromUtf8(spec.url), QUrl::StrictMode);
        if (!u.isValid() || u.host().isEmpty() || !u.userInfo().isEmpty() || u.hasFragment() ||
            u.port(1) < 1 || spec.url.size() > 8192)
            throw std::runtime_error(
                "Use an RTSP or RTSPS source address without embedded credentials or fragments.");
        return rtsp::resolve(u, u, u.toEncoded());
    }
    static QUrl endpoint(const QUrl& url) {
        auto u = url;
        const bool tls = u.scheme() == "rtsps";
        u.setScheme(tls ? "https" : "http");
        if (u.port() < 0)
            u.setPort(tls ? 322 : 554);
        return u;
    }
    QByteArray line(QByteArray bytes = {}) {
        while (!bytes.endsWith("\r\n")) {
            if (bytes.size() > 8192)
                invalid();
            bytes += stream_.read(1);
        }
        bytes.chop(2);
        if (std::any_of(bytes.begin(), bytes.end(),
                        [](unsigned char c) { return (c < 32 && c != '\t') || c == 127; }))
            invalid();
        return bytes;
    }
    void packet() {
        const auto header = stream_.read(3);
        const auto channel = static_cast<unsigned char>(header[0]);
        const auto length =
            (static_cast<unsigned char>(header[1]) << 8) | static_cast<unsigned char>(header[2]);
        if (!length)
            invalid();
        const auto bytes = stream_.read(length, channel % 2 == 0);
        if (assembly_) {
            assembly_->packet(channel, bytes);
            if (channel % 2 == 0)
                lastMedia_ = Clock::now();
            if (assembly_->ended()) {
                assembly_->finish(true);
                throw StreamBoundary{};
            }
        } else {
            if (queued_.size() >= 1024 || queuedBytes_ + bytes.size() > 8 * 1024 * 1024)
                invalid();
            queuedBytes_ += bytes.size();
            queued_.push_back({channel, bytes});
        }
    }
    Response response() {
        QByteArray first;
        do {
            first = stream_.read(1);
            if (first == "$")
                packet();
        } while (first == "$");
        const auto status = line(first);
        if (!status.startsWith("RTSP/1.0 ") || status.size() < 13 || status[12] != ' ')
            invalid();
        bool ok = false;
        Response r;
        r.status = status.mid(9, 3).toInt(&ok);
        if (!ok || r.status < 100 || r.status > 599)
            invalid();
        qsizetype total = status.size();
        unsigned count = 0;
        for (;;) {
            const auto h = line();
            total += h.size() + 2;
            if (total > 32768 || ++count > 128)
                invalid();
            if (h.isEmpty())
                break;
            const auto at = h.indexOf(':');
            if (at < 1)
                invalid();
            const auto name = h.left(at).toLower();
            if (std::any_of(name.begin(), name.end(), [](unsigned char c) {
                    return !(c >= 'a' && c <= 'z') && !(c >= '0' && c <= '9') && c != '-';
                }))
                invalid();
            const auto value = h.mid(at + 1).trimmed();
            if (name == "www-authenticate") {
                if (r.challenges.size() >= 8)
                    invalid();
                r.challenges.append(value);
            } else {
                if (r.headers.contains(name))
                    invalid();
                r.headers.insert(name, value);
            }
        }
        const auto cseq = r.headers.value("cseq").toULongLong(&ok);
        if (!ok || cseq != sequence_)
            invalid();
        if (r.headers.contains("content-length")) {
            const auto raw = r.headers["content-length"];
            const auto n = raw.toULongLong(&ok);
            if (!ok || n > 256 * 1024 || raw.isEmpty() ||
                std::any_of(raw.begin(), raw.end(), [](unsigned char c) { return c < '0' || c > '9'; }))
                invalid();
            r.body = stream_.read(n);
        }
        return r;
    }
    QByteArray request(const QByteArray& method, const QUrl& url, const QByteArray& extra = {}) {
        if (sequence_ == 1000000)
            throw std::runtime_error("RTSP control request bound exceeded.");
        const auto uri = url.toEncoded();
        QByteArray bytes = method + ' ' + uri + " RTSP/1.0\r\nCSeq: " + QByteArray::number(++sequence_) +
                           "\r\nUser-Agent: " + QByteArray::fromStdString(spec_.userAgent) + "\r\n";
        if (!session_.isEmpty())
            bytes += "Session: " + session_ + "\r\n";
        const auto authorization = authentication_.header(method, uri);
        if (!authorization.isEmpty())
            bytes += "Authorization: " + authorization + "\r\n";
        if (method == "GET_PARAMETER")
            bytes += "Content-Length: 0\r\n";
        return bytes + extra + "\r\n";
    }
    void session(const Response& r, bool required) {
        const auto header = r.headers.value("session");
        if (header.isEmpty()) {
            if (required)
                invalid();
            return;
        }
        const auto parts = header.split(';');
        const auto token = parts[0].trimmed();
        if (token.isEmpty() || token.size() > 256 ||
            std::any_of(token.begin(), token.end(),
                        [](unsigned char c) { return c <= 32 || c >= 127 || c == '"'; }))
            invalid();
        if (!session_.isEmpty() && session_ != token)
            invalid();
        session_ = token;
        for (auto p : parts) {
            p = p.trimmed();
            if (p.toLower().startsWith("timeout=")) {
                bool ok = false;
                const auto n = p.mid(8).toInt(&ok);
                if (!ok || n < 2 || n > 86400)
                    invalid();
                timeout_ = n;
            }
        }
    }
    Response transact(const QByteArray& method, const QUrl& url, const QByteArray& extra = {}) {
        struct Reset {
            StreamSession& stream;
            ~Reset() { stream.deadline({}); }
        } reset{stream_};
        stream_.deadline(Clock::now() + std::chrono::seconds(15));
        for (int attempt = 0; attempt < 3; ++attempt) {
            stream_.write(request(method, url, extra));
            auto r = response();
            if (r.status != 401) {
                if (r.status >= 300 && r.status < 400)
                    throw std::runtime_error("RTSP redirects require an explicitly reviewed source address.");
                return r;
            }
            if (attempt == 2)
                break;
            authentication_.challenge(r.challenges);
        }
        throw std::runtime_error("RTSP source authentication failed; reenter its username and password.");
    }
    static void success(const Response& r) {
        if (r.status != 200)
            throw std::runtime_error(
                "RTSP source refused the request; check the address, access and supported stream profile.");
    }

  public:
    RtspSession(const DownloadSpec& spec, TransferControl& control, Recording& recording)
        : spec_(spec), recording_(recording), source_(source(spec)),
          authentication_(rtsp::credentials(spec.authorization)),
          stream_(endpoint(source_), spec, control, recording) {}
    ~RtspSession() {
        if (!session_.isEmpty())
            try {
                stream_.closingWrite(request("TEARDOWN", source_));
            } catch (...) {
            }
    }
    void run() {
        try {
            execute();
        } catch (const StreamBoundary&) {
            recording_.check();
            if (!assembly_)
                throw std::runtime_error("RTSP stopped before media negotiation.");
            assembly_->finish(false);
        }
    }
    void execute() {
        auto reply = transact("DESCRIBE", source_, "Accept: application/sdp\r\n");
        success(reply);
        if (reply.headers.value("content-type").split(';')[0].trimmed().toLower() != "application/sdp")
            invalid();
        auto description = rtsp::describe(reply.body, source_, reply.headers.value("content-base"));
        for (const auto& track : description.tracks) {
            const auto pair = QByteArray::number(track.channel) + '-' + QByteArray::number(track.channel + 1);
            reply = transact("SETUP", track.control,
                             "Transport: RTP/AVP/TCP;unicast;interleaved=" + pair + "\r\n");
            success(reply);
            session(reply, true);
            const auto transport = reply.headers.value("transport").toLower();
            const auto match = QRegularExpression("(?:^|;)\\s*interleaved=([0-9]+)-([0-9]+)(?:;|$)")
                                   .match(QString::fromLatin1(transport));
            if (!transport.startsWith("rtp/avp/tcp;") || transport.contains("multicast") ||
                !match.hasMatch() || match.captured(1).toUInt() != track.channel ||
                match.captured(2).toUInt() != track.channel + 1)
                throw std::runtime_error(
                    "RTSP source did not accept the selected TCP interleaved channel pair.");
        }
        reply = transact("PLAY", description.aggregate);
        success(reply);
        session(reply, false);
        rtsp::playClocks(description, reply.headers.value("rtp-info"), source_);
        assembly_ =
            std::make_unique<rtsp::Assembly>(description.tracks, [&](const QByteArray& bytes, bool media) {
                return recording_.append(bytes, media);
            });
        for (auto& p : queued_) {
            assembly_->packet(p.channel, p.bytes);
            if (assembly_->ended()) {
                assembly_->finish(true);
                throw StreamBoundary{};
            }
        }
        queued_.clear();
        queuedBytes_ = 0;
        auto heartbeat = Clock::now() + std::chrono::seconds(std::min(20, timeout_ / 2));
        bool options = false;
        for (;;) {
            stream_.check();
            if (Clock::now() >= heartbeat) {
                reply = transact(options ? "OPTIONS" : "GET_PARAMETER", description.aggregate);
                if (!options && (reply.status == 405 || reply.status == 501)) {
                    options = true;
                    reply = transact("OPTIONS", description.aggregate);
                }
                success(reply);
                session(reply, false);
                heartbeat = Clock::now() + std::chrono::seconds(std::min(20, timeout_ / 2));
            }
            if (Clock::now() - lastMedia_ > std::chrono::seconds(30))
                throw std::runtime_error("RTSP source stopped sending media.");
            const auto first = stream_.tryByte();
            if (!first) {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
                continue;
            }
            if (*first != '$')
                invalid();
            packet();
        }
    }
};
} // namespace
void recordRtsp(const DownloadSpec& spec, TransferControl& control, Recording& recording) {
    try {
        RtspSession(spec, control, recording).run();
    } catch (const StreamBoundary&) {
        recording.check();
        throw std::runtime_error("RTSP stopped before complete media negotiation.");
    }
}
} // namespace maskpilot::live
