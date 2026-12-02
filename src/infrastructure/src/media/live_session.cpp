#include "live_session.h"
#include "../filesystem/transfer_files.h"
#include "../network/curl_runtime.h"
#include "../network/proxy_options.h"
#include "live_playlist.h"
#include <QByteArray>
#include <QRegularExpression>
#include <QUrlQuery>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <curl/curl.h>
#include <limits>
#include <maskpilot/infrastructure/adapters.h>
#include <memory>
#include <openssl/crypto.h>
#include <stdexcept>
#include <thread>

namespace maskpilot::live {
using Clock = std::chrono::steady_clock;
namespace files = transfer_files;
Recording::Recording(const Task& task, TransferControl& control,
                     const std::function<void(TransferEvent)>& callback)
    : task_(task), control_(control), callback_(callback) {}
Recording::~Recording() {
    if (file_)
        fclose(file_);
}
bool Recording::ended() const {
    return remaining() == 0 || control_.finish ||
           Clock::now() - started_ >= std::chrono::seconds(task_.spec.live.durationSeconds);
}
void Recording::check() const {
    if (control_.pause || control_.cancel ||
        (control_.payloadBudget && (control_.payloadBudget->exhausted() || control_.payloadBudget->failed())))
        throw Interrupted{};
}
void Recording::open(const std::filesystem::path& path) {
    file_ = files::openFile(path, L"wb");
    if (!file_)
        throw std::runtime_error("Cannot open the owned live recording file.");
}
std::int64_t Recording::remaining() const { return task_.spec.live.maxBytes - written_; }
bool Recording::append(const QByteArray& bytes, bool media) {
    check();
    if (bytes.size() > remaining())
        return false;
    if (fwrite(bytes.data(), 1, static_cast<size_t>(bytes.size()), file_) !=
        static_cast<size_t>(bytes.size()))
        throw std::runtime_error("Cannot write live recording. Check disk space.");
    written_ += bytes.size();
    media_ |= media;
    progress();
    return true;
}
void Recording::progress(bool force) {
    const auto now = Clock::now();
    if (!force && now - notified_ < std::chrono::milliseconds(200))
        return;
    notified_ = now;
    TransferEvent event;
    event.downloaded = written_;
    const auto ms = std::max<std::int64_t>(
        1, std::chrono::duration_cast<std::chrono::milliseconds>(now - started_).count());
    event.speed = static_cast<std::int64_t>(written_ * 1000.0 / ms);
    callback_(event);
}
void Recording::close() {
    if (!media_)
        throw std::runtime_error("No complete media was recorded; no output was published.");
    files::syncFile(file_);
    if (fclose(file_) != 0) {
        file_ = nullptr;
        throw std::runtime_error("Cannot close live recording.");
    }
    file_ = nullptr;
}
std::int64_t Recording::size() const { return written_; }
void Recording::useProcessedSize(std::int64_t size) {
    if (size <= 0 || size > task_.spec.live.maxBytes)
        throw std::runtime_error("Processed live output exceeds its size limit.");
    written_ = size;
}

Http::Http(const DownloadSpec& spec, TransferControl& control, Recording& recording)
    : spec_(spec), control_(control), recording_(recording),
      origin_(QString::fromUtf8(spec.url), QUrl::StrictMode) {}
// false means a deliberate recording boundary, never a transport success.
bool Http::get(QUrl& url, const std::function<bool(const QByteArray&)>& sink, bool media,
               std::int64_t bodyLimit, const std::optional<live::ByteRange>& range) {
    for (int redirects = 0; redirects <= 5; ++redirects) {
        recording_.check();
        if (recording_.ended())
            return false;
        live::resolve(origin_, url, QString::fromUtf8(url.toEncoded()), spec_.mediaOrigins);
        const std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> easy(curl_easy_init(), curl_easy_cleanup);
        if (!easy)
            throw std::runtime_error("Cannot create live HTTP transfer.");
        struct State {
            Recording& recording;
            TransferControl& control;
            const std::function<bool(const QByteArray&)>& sink;
            std::int64_t limit, received = 0;
            bool media, boundary = false;
            long status = 0;
            std::size_t headerBytes = 0;
            QByteArray location;
            bool locationSeen = false;
            std::string error;
            QByteArray contentRange;
            bool contentRangeSeen = false;
            bool ranged = false;
        } state{recording_, control_, sink, bodyLimit, 0, media};
        state.ranged = range.has_value();
        const auto set = [&](CURLoption option, auto value) {
            if (curl_easy_setopt(easy.get(), option, value) != CURLE_OK)
                throw std::runtime_error("Cannot configure live HTTP transfer.");
        };
        const auto encoded = url.toEncoded();
        set(CURLOPT_URL, encoded.constData());
        set(CURLOPT_PROTOCOLS_STR, "http,https");
        set(CURLOPT_FOLLOWLOCATION, 0L);
        set(CURLOPT_NOSIGNAL, 1L);
        set(CURLOPT_CONNECTTIMEOUT, 15L);
        set(CURLOPT_LOW_SPEED_LIMIT, 1L);
        set(CURLOPT_LOW_SPEED_TIME, 30L);
        set(CURLOPT_SSL_VERIFYPEER, 1L);
        set(CURLOPT_SSL_VERIFYHOST, 2L);
        set(CURLOPT_NETRC, CURL_NETRC_IGNORED);
        set(CURLOPT_USERAGENT, spec_.userAgent.c_str());
        set(CURLOPT_HTTP_CONTENT_DECODING, 0L);
        set(CURLOPT_SUPPRESS_CONNECT_HEADERS, 1L);
        set(CURLOPT_HEADEROPT, static_cast<long>(CURLHEADER_SEPARATE));
        network::configureProxy(easy.get(), spec_);
        curl_slist* headers = nullptr;
        const auto add = [&](const std::string& name, const std::string& value) {
            if (value.empty())
                return;
            auto* next = curl_slist_append(headers, (name + ": " + value).c_str());
            if (!next) {
                curl_slist_free_all(headers);
                headers = nullptr;
                throw std::runtime_error("Cannot allocate live request headers.");
            }
            headers = next;
        };
        add("Accept-Encoding", "identity");
        const auto* rule = static_cast<const MediaOriginAccess*>(nullptr);
        if (!live::sameOrigin(origin_, url)) {
            const auto target = mediaOrigin(url.toEncoded().toStdString());
            for (const auto& candidate : spec_.mediaOrigins)
                if (mediaOrigin(candidate.origin, true) == target)
                    rule = &candidate;
            if (!rule)
                throw std::runtime_error("Unapproved live source origin.");
        }
        add("Cookie", rule ? rule->cookie : spec_.cookie);
        add("Authorization", rule ? rule->authorization : spec_.authorization);
        if (!rule && !spec_.referrer.empty()) {
            auto referrer = QUrl(QString::fromUtf8(spec_.referrer));
            referrer.setPath("/");
            referrer.setQuery(QString{});
            referrer.setFragment(QString{});
            referrer.setUserInfo(QString{});
            add("Referer", referrer.toEncoded().toStdString());
        }
        for (const auto& [name, value] : rule ? rule->headers : spec_.headers)
            add(name, value);
        if (range)
            add("Range", "bytes=" + std::to_string(range->offset) + "-" +
                             std::to_string(range->offset + range->length - 1));
        const std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)> headerOwner(headers,
                                                                                      curl_slist_free_all);
        set(CURLOPT_HTTPHEADER, headers);
        set(CURLOPT_HEADERDATA, &state);
        set(
            CURLOPT_HEADERFUNCTION, +[](char* data, size_t size, size_t count, void* opaque) -> size_t {
                auto& s = *static_cast<State*>(opaque);
                const auto n = size * count;
                try {
                    s.headerBytes += n;
                    if (s.headerBytes > 64 * 1024)
                        throw std::runtime_error("Live response headers exceed the limit.");
                    const QByteArray line(data, static_cast<qsizetype>(n));
                    if (line.startsWith("HTTP/")) {
                        s.status = line.split(' ').value(1).toLong();
                        s.location.clear();
                        s.locationSeen = false;
                        s.contentRange.clear();
                        s.contentRangeSeen = false;
                    } else {
                        const auto colon = line.indexOf(':');
                        const auto key = line.left(colon).trimmed().toLower();
                        if (colon > 0 && key == "location") {
                            if (s.locationSeen)
                                throw std::runtime_error("Ambiguous live redirect.");
                            s.location = line.mid(colon + 1).trimmed();
                            s.locationSeen = true;
                        }
                        if (colon > 0 && key == "content-encoding" &&
                            line.mid(colon + 1).trimmed().toLower() != "identity")
                            throw std::runtime_error("Encoded live responses are unsupported.");
                        if (colon > 0 && key == "content-range") {
                            if (s.contentRangeSeen)
                                throw std::runtime_error("Ambiguous live content range.");
                            s.contentRange = line.mid(colon + 1).trimmed();
                            s.contentRangeSeen = true;
                        }
                    }
                    return n;
                } catch (const std::exception& e) {
                    s.error = e.what();
                    return 0;
                }
            });
        set(CURLOPT_WRITEDATA, &state);
        set(
            CURLOPT_WRITEFUNCTION, +[](char* data, size_t size, size_t count, void* opaque) -> size_t {
                auto& s = *static_cast<State*>(opaque);
                const auto n = size * count;
                try {
                    s.recording.check();
                    if (s.recording.ended()) {
                        s.boundary = true;
                        return 0;
                    }
                    if (n > static_cast<std::uint64_t>(s.limit - s.received))
                        throw std::runtime_error("Live response exceeds its bounded size.");
                    s.received += static_cast<std::int64_t>(n);
                    if (s.status != (s.ranged ? 206 : 200))
                        return n;
                    if (s.media && s.control.payloadBudget && s.control.payloadBudget->accept(n) != n)
                        throw Interrupted{};
                    if (!s.sink(QByteArray(data, static_cast<qsizetype>(n)))) {
                        s.boundary = true;
                        return 0;
                    }
                    return n;
                } catch (const Interrupted&) {
                    return 0;
                } catch (const std::exception& e) {
                    s.error = e.what();
                    return 0;
                }
            });
        set(CURLOPT_NOPROGRESS, 0L);
        set(CURLOPT_XFERINFODATA, &state);
        set(
            CURLOPT_XFERINFOFUNCTION,
            +[](void* opaque, curl_off_t, curl_off_t, curl_off_t, curl_off_t) -> int {
                auto& s = *static_cast<State*>(opaque);
                s.boundary |= s.recording.ended();
                return s.boundary || s.control.pause || s.control.cancel ||
                       (s.control.payloadBudget &&
                        (s.control.payloadBudget->exhausted() || s.control.payloadBudget->failed()));
            });
        struct Multi {
            CURLM* value = curl_multi_init();
            CURL* easy;
            explicit Multi(CURL* e) : easy(e) {
                if (!value || curl_multi_add_handle(value, e) != CURLM_OK) {
                    if (value)
                        curl_multi_cleanup(value);
                    throw std::runtime_error("Cannot schedule live HTTP transfer.");
                }
            }
            ~Multi() {
                curl_multi_remove_handle(value, easy);
                curl_multi_cleanup(value);
            }
        } multi(easy.get());
        int running = 1;
        while (running) {
            recording_.check();
            if (recording_.ended()) {
                state.boundary = true;
                break;
            }
            set(CURLOPT_MAX_RECV_SPEED_LARGE,
                static_cast<curl_off_t>(std::max<std::int64_t>(0, control_.speedLimit.load())));
            if (curl_multi_perform(multi.value, &running) != CURLM_OK)
                throw std::runtime_error("Live transfer scheduling failed.");
            recording_.progress();
            if (running)
                curl_multi_poll(multi.value, nullptr, 0, 100, nullptr);
        }
        recording_.check();
        if (!state.error.empty())
            throw std::runtime_error(state.error);
        if (state.boundary)
            return false;
        int messages = 0;
        const auto* message = curl_multi_info_read(multi.value, &messages);
        if (!message || message->msg != CURLMSG_DONE || message->data.result != CURLE_OK)
            throw std::runtime_error(
                "Live source connection failed or ended incompletely; no output published.");
        if (state.status == 301 || state.status == 302 || state.status == 303 || state.status == 307 ||
            state.status == 308) {
            if (redirects == 5 || !state.locationSeen)
                throw std::runtime_error("Live redirect limit or missing destination.");
            url = live::resolve(origin_, url, QString::fromUtf8(state.location), spec_.mediaOrigins);
            continue;
        }
        if (state.status != (range ? 206 : 200))
            throw std::runtime_error("Live source refused the request. Check its address and login.");
        if (range) {
            const auto match = QRegularExpression("^bytes ([0-9]+)-([0-9]+)/([0-9]+)$")
                                   .match(QString::fromLatin1(state.contentRange));
            bool firstOk = false, lastOk = false, totalOk = false;
            const auto first = match.captured(1).toLongLong(&firstOk);
            const auto last = match.captured(2).toLongLong(&lastOk);
            const auto total = match.captured(3).toLongLong(&totalOk);
            if (!match.hasMatch() || !firstOk || !lastOk || !totalOk || first != range->offset ||
                last != range->offset + range->length - 1 || total <= last || state.received != range->length)
                throw std::runtime_error(
                    "Live byte-range response does not match the requested complete range.");
        } else if (state.contentRangeSeen)
            throw std::runtime_error("Unexpected live partial response.");
        return true;
    }
    throw std::runtime_error("Live redirect limit exceeded.");
}

} // namespace maskpilot::live
