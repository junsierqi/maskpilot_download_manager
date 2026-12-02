#include "rtmp_recording.h"
#include "../network/stream_connection.h"
#include "rtmp_protocol.h"
#include <QUrlQuery>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <openssl/rand.h>
#include <optional>
#include <stdexcept>
#include <thread>
namespace maskpilot::live {
namespace {
struct Boundary {};
using Clock = std::chrono::steady_clock;
using namespace rtmp;
class Session {
    const DownloadSpec& spec_;
    TransferControl& control_;
    Recording& record_;
    network::StreamConnection connection_;
    Decoder decoder_;
    std::uint64_t received_ = 0, acknowledged_ = 0;
    std::uint32_t window_ = 0, stream_ = 0;
    Clock::time_point rateAt_ = Clock::now();
    std::int64_t rateBytes_ = 0;
    bool connected_ = false, created_ = false, playing_ = false, aac_ = false, avc_ = false;
    std::optional<std::uint32_t> base_, audioTime_, videoTime_;
    bool audioPayload_ = false, videoPayload_ = false;
    void check() {
        record_.check();
        if (record_.ended())
            throw Boundary{};
        record_.progress();
    }
    QByteArray read(std::size_t n, bool media = false) {
        auto bytes = connection_.read(
            n, [&] { check(); },
            [&](std::size_t got) {
                received_ += got;
                if (window_ && received_ - acknowledged_ >= window_) {
                    send(3, integer(static_cast<std::uint32_t>(received_)), 0, 2);
                    acknowledged_ = received_;
                }
                if (media && control_.payloadBudget && control_.payloadBudget->accept(got) != got)
                    throw Interrupted{};
                const auto limit = control_.speedLimit.load();
                if (limit <= 0) {
                    rateAt_ = Clock::now();
                    rateBytes_ = 0;
                    return;
                }
                rateBytes_ += got;
                while (std::chrono::duration<double>(Clock::now() - rateAt_).count() * limit < rateBytes_) {
                    check();
                    std::this_thread::sleep_for(std::chrono::milliseconds(5));
                }
                if (Clock::now() - rateAt_ >= std::chrono::seconds(1)) {
                    rateAt_ = Clock::now();
                    rateBytes_ = 0;
                }
            });
        return bytes;
    }
    void send(unsigned type, const QByteArray& body, std::uint32_t stream = 0, unsigned channel = 3) {
        connection_.write(encode({0, stream, type, body}, channel), [&] { check(); });
    }
    void invoke(const QString& name, double id, const QVariantList& args = {}, std::uint32_t stream = 0) {
        QByteArray bytes = amf(name) + amf(id);
        for (const auto& v : args)
            bytes += amf(v);
        send(20, bytes, stream);
    }
    void message(const Message& m) {
        const auto need = [&](qsizetype n) {
            if (m.body.size() != n || m.stream != 0)
                throw std::runtime_error("Invalid RTMP control message.");
        };
        if (m.type == 1) {
            need(4);
            decoder_.chunkSize(number(m.body, 0));
            return;
        }
        if (m.type == 2) {
            need(4);
            decoder_.abort(number(m.body, 0));
            return;
        }
        if (m.type == 3) {
            need(4);
            return;
        }
        if (m.type == 5) {
            need(4);
            window_ = number(m.body, 0);
            if (!window_)
                throw std::runtime_error("Invalid RTMP acknowledgement window.");
            return;
        }
        if (m.type == 6) {
            need(5);
            if (number(m.body, 4, 1) > 2)
                throw std::runtime_error("Invalid RTMP bandwidth control.");
            send(5, m.body.left(4), 0, 2);
            return;
        }
        if (m.type == 4) {
            if (m.stream || m.body.size() < 2)
                throw std::runtime_error("Invalid RTMP user control.");
            const auto event = number(m.body, 0, 2);
            if (m.body.size() != (event == 3 ? 10 : 6))
                throw std::runtime_error("Invalid RTMP user control size.");
            if (event == 6)
                send(4, integer(7, 2) + m.body.mid(2), 0, 2);
            // EOF is a transport hint, not a verified command completion.
            return;
        }
        if (m.type == 20 || m.type == 17) {
            auto bytes = m.body;
            if (m.type == 17) {
                if (bytes.isEmpty() || bytes[0] != 0)
                    throw std::runtime_error("Unsupported RTMP command encoding.");
                bytes.remove(0, 1);
            }
            const auto values = command(bytes);
            if (values.size() < 2 || values[0].metaType().id() != QMetaType::QString ||
                values[1].metaType().id() != QMetaType::Double)
                throw std::runtime_error("Invalid RTMP command response.");
            const auto name = values[0].toString();
            const auto id = values[1].toDouble();
            if (name == "_error")
                throw std::runtime_error("RTMP source refused playback; check its address and access token.");
            if (name == "_result" && id == 1) {
                if (connected_ || values.size() < 4 ||
                    values[3].toMap().value("code").toString() != "NetConnection.Connect.Success")
                    throw std::runtime_error("RTMP connection negotiation failed.");
                connected_ = true;
                invoke("createStream", 2, {QVariant{}});
                return;
            }
            if (name == "_result" && id == 2) {
                if (!connected_ || created_ || values.size() < 4)
                    throw std::runtime_error("Unexpected RTMP stream negotiation.");
                const auto n = values[3].toDouble();
                if (values[3].metaType().id() != QMetaType::Double || n < 1 || n > 2147483647 ||
                    n != std::floor(n))
                    throw std::runtime_error("Invalid RTMP stream identity.");
                stream_ = static_cast<std::uint32_t>(n);
                created_ = true;
                const QUrl url(QString::fromUtf8(spec_.url), QUrl::StrictMode);
                auto path = url.path(QUrl::FullyDecoded);
                path = path.mid(path.indexOf('/', 1) + 1);
                if (url.hasQuery())
                    path += '?' + url.query(QUrl::FullyEncoded);
                invoke("play", 0, {QVariant{}, path, -1000.0}, stream_);
                send(4, integer(3, 2) + integer(stream_) + integer(1000), 0, 2);
                return;
            }
            if (name == "onStatus") {
                if (!created_ || m.stream != stream_ || values.size() < 4)
                    throw std::runtime_error("Unexpected RTMP playback status.");
                const auto info = values[3].toMap();
                const auto code = info.value("code").toString();
                if (info.value("level").toString() == "error")
                    throw std::runtime_error("RTMP playback failed; check the stream and access token.");
                if (code == "NetStream.Play.Start") {
                    playing_ = true;
                    return;
                }
                if (code == "NetStream.Play.Stop" || code == "NetStream.Play.Complete" ||
                    code == "NetStream.Play.UnpublishNotify") {
                    if (!playing_)
                        throw std::runtime_error("RTMP source stopped before playback.");
                    throw Boundary{};
                }
            }
            return;
        }
        if (m.type == 8 || m.type == 9 || m.type == 18) {
            if (!playing_ || m.stream != stream_)
                throw std::runtime_error("RTMP media arrived outside the selected playback stream.");
            auto media = m;
            bool payload = false;
            if (m.type == 8) {
                const auto codec = number(m.body, 0, 1) >> 4;
                if (codec == 10) {
                    if (m.body.size() < 2 || number(m.body, 1, 1) > 1)
                        throw std::runtime_error("Invalid RTMP AAC packet.");
                    if (m.body[1] == 0) {
                        if (m.body.size() < 4)
                            throw std::runtime_error("Invalid RTMP AAC configuration.");
                        aac_ = true;
                    } else {
                        if (!aac_ || m.body.size() < 3)
                            throw std::runtime_error("RTMP AAC configuration is missing.");
                        payload = true;
                    }
                } else if (codec == 2) {
                    if (m.body.size() < 2)
                        throw std::runtime_error("Empty RTMP MP3 packet.");
                    payload = true;
                } else
                    throw std::runtime_error("Unsupported RTMP audio codec; classic AAC or MP3 is required.");
            } else if (m.type == 9) {
                const auto flags = number(m.body, 0, 1);
                if ((flags & 15) != 7 || (flags >> 4) < 1 || (flags >> 4) > 5 || m.body.size() < 5 ||
                    number(m.body, 1, 1) > 2)
                    throw std::runtime_error("Unsupported RTMP video codec; classic AVC is required.");
                if (m.body[1] == 0) {
                    if (m.body.size() < 12)
                        throw std::runtime_error("Invalid RTMP AVC configuration.");
                    avc_ = true;
                } else if (m.body[1] == 1) {
                    if (!avc_ || m.body.size() < 9)
                        throw std::runtime_error("RTMP AVC configuration is missing.");
                    payload = true;
                }
            } else {
                const auto values = command(m.body);
                if (values.isEmpty() || values[0].metaType().id() != QMetaType::QString)
                    throw std::runtime_error("Invalid RTMP metadata.");
                if (values[0].toString() == "@setDataFrame")
                    media.body.remove(0, amf(values[0]).size());
            }
            if (payload && !base_)
                base_ = m.timestamp;
            const auto timestamp = base_ ? m.timestamp - *base_ : 0;
            if (timestamp > 172800000)
                throw std::runtime_error("RTMP media timestamp reset or exceeded the recording window.");
            if (payload) {
                auto& last = m.type == 8 ? audioTime_ : videoTime_;
                if (last && timestamp < *last)
                    throw std::runtime_error("RTMP media clock moved backwards.");
                if (m.type == 9 && !videoPayload_ && (number(m.body, 0, 1) >> 4) != 1)
                    throw std::runtime_error("RTMP AVC recording must begin with a keyframe.");
                last = timestamp;
            }
            if (!record_.append(flvTag(media, timestamp), payload))
                throw Boundary{};
            if (payload) {
                if (m.type == 8)
                    audioPayload_ = true;
                else
                    videoPayload_ = true;
            }
            return;
        }
        // Aggregated/encrypted/enhanced messages cannot silently lose required media.
        if (m.type == 15 || m.type == 16 || m.type == 19 || m.type == 22)
            throw std::runtime_error("Unsupported RTMP media or shared-object profile.");
        throw std::runtime_error("Unsupported RTMP message type.");
    }
    static QUrl endpoint(const DownloadSpec& spec) {
        QUrl url(QString::fromUtf8(spec.url), QUrl::StrictMode);
        const auto path = url.path(QUrl::FullyDecoded);
        const auto slash = path.indexOf('/', 1);
        if (!url.isValid() || url.host().isEmpty() || !url.userInfo().isEmpty() || url.hasFragment() ||
            url.port(1) < 1 || url.port(1) > 65535 || slash <= 1 || slash == path.size() - 1 ||
            spec.url.size() > 8192 || std::any_of(path.begin(), path.end(), [](QChar c) {
                return c.unicode() < 32 || c.unicode() == 127;
            }))
            throw std::runtime_error(
                "Use an RTMP or RTMPS app/stream address without embedded credentials or fragments.");
        const bool tls = url.scheme() == "rtmps";
        url.setScheme(tls ? "https" : "http");
        if (url.port() < 0)
            url.setPort(tls ? 443 : 1935);
        return url;
    }

  public:
    Session(const DownloadSpec& spec, TransferControl& control, Recording& record)
        : spec_(spec), control_(control), record_(record),
          connection_(endpoint(spec), spec, [&] { check(); }) {}
    void run() {
        try {
            execute();
        } catch (const Boundary&) {
            record_.check();
            if ((aac_ && !audioPayload_) || (avc_ && !videoPayload_))
                throw std::runtime_error("RTMP stopped before complete media for every configured track.");
        }
    }
    void execute() {
        QByteArray c1(1536, 0);
        if (RAND_bytes(reinterpret_cast<unsigned char*>(c1.data() + 8), 1528) != 1)
            throw std::runtime_error("Cannot create RTMP handshake entropy.");
        connection_.write(QByteArray(1, 3) + c1, [&] { check(); });
        const auto s0 = read(1);
        if (s0[0] != 3)
            throw std::runtime_error("Unsupported RTMP handshake version.");
        const auto s1 = read(1536);
        connection_.write(s1, [&] { check(); });
        const auto s2 = read(1536);
        if (s2.left(4) != c1.left(4) || s2.mid(8) != c1.mid(8))
            throw std::runtime_error("RTMP source requires an unsupported handshake profile.");
        const QUrl url(QString::fromUtf8(spec_.url), QUrl::StrictMode);
        const auto path = url.path(QUrl::FullyDecoded);
        const auto app = path.mid(1, path.indexOf('/', 1) - 1);
        auto tc = url;
        tc.setPath('/' + app);
        tc.setQuery(QString{});
        tc.setFragment(QString{});
        QVariantMap options{{"app", app},
                            {"tcUrl", QString::fromUtf8(tc.toEncoded())},
                            {"fpad", false},
                            {"capabilities", 15.0},
                            {"audioCodecs", 4071.0},
                            {"videoCodecs", 252.0},
                            {"videoFunction", 1.0},
                            {"objectEncoding", 0.0}};
        invoke("connect", 1, {options});
        if (!record_.append(QByteArray::fromHex("464c5601050000000900000000"), false))
            throw Boundary{};
        for (;;) {
            check();
            const auto m = decoder_.next([&](std::size_t n, bool media) { return read(n, media); });
            message(m);
            if (window_ && received_ - acknowledged_ >= window_) {
                send(3, integer(static_cast<std::uint32_t>(received_)), 0, 2);
                acknowledged_ = received_;
            }
        }
    }
};
} // namespace
void recordRtmp(const DownloadSpec& spec, TransferControl& control, Recording& record) {
    try {
        Session(spec, control, record).run();
    } catch (const Boundary&) {
        record.check();
    }
}
} // namespace maskpilot::live
