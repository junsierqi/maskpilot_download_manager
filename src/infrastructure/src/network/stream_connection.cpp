#include "stream_connection.h"
#include "curl_runtime.h"
#include "proxy_options.h"
#include <QFile>
#include <QFileInfo>
#include <chrono>
#include <curl/curl.h>
#include <stdexcept>
#include <thread>
namespace maskpilot::network {
using Clock = std::chrono::steady_clock;
struct StreamConnection::Impl {
    CURL* easy = nullptr;
    CURLM* multi = nullptr;
    bool added = false;
    ~Impl() {
        if (added)
            curl_multi_remove_handle(multi, easy);
        if (easy)
            curl_easy_cleanup(easy);
        if (multi)
            curl_multi_cleanup(multi);
    }
};
namespace {
void wait(const std::function<void()>& check, Clock::time_point until) {
    check();
    if (Clock::now() >= until)
        throw std::runtime_error("Stream connection stalled.");
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
}
} // namespace
StreamConnection::StreamConnection(const QUrl& endpoint, const DownloadSpec& spec,
                                   const std::function<void()>& check)
    : impl_(std::make_unique<Impl>()) {
    initializeCurl();
    auto& s = *impl_;
    s.easy = curl_easy_init();
    s.multi = curl_multi_init();
    if (!s.easy || !s.multi)
        throw std::runtime_error("Cannot create native stream connection.");
    const auto set = [&](CURLoption o, auto v) {
        if (curl_easy_setopt(s.easy, o, v) != CURLE_OK)
            throw std::runtime_error("Cannot configure native stream connection.");
    };
    auto url = endpoint;
    url.setPath("/");
    url.setQuery(QString{});
    url.setFragment(QString{});
    url.setUserInfo(QString{});
    const auto encoded = url.toEncoded();
    set(CURLOPT_URL, encoded.constData());
    set(CURLOPT_PROTOCOLS_STR, "http,https");
    set(CURLOPT_CONNECT_ONLY, 1L);
    set(CURLOPT_CONNECTTIMEOUT_MS, 15000L);
    set(CURLOPT_NOSIGNAL, 1L);
    set(CURLOPT_TCP_NODELAY, 1L);
    set(CURLOPT_TCP_KEEPALIVE, 1L);
    set(CURLOPT_HTTPPROXYTUNNEL, 1L);
    // These are binary protocols, so never negotiate an HTTP application protocol on TLS.
    set(CURLOPT_SSL_ENABLE_ALPN, 0L);
    set(CURLOPT_SSL_VERIFYPEER, 1L);
    set(CURLOPT_SSL_VERIFYHOST, 2L);
    set(CURLOPT_NETRC, CURL_NETRC_IGNORED);
    const auto ca = qEnvironmentVariable("MASKPILOT_STREAM_CA_BUNDLE");
    const auto caBytes = QFile::encodeName(ca);
    if (endpoint.scheme() == "https" && !ca.isEmpty()) {
        const QFileInfo info(ca);
        if (!info.isAbsolute() || !info.isFile() || info.isSymLink())
            throw std::runtime_error(
                "The configured native stream CA bundle must be an absolute regular PEM file.");
        set(CURLOPT_CAINFO, caBytes.constData());
    }
    configureProxy(s.easy, spec);
    if (curl_multi_add_handle(s.multi, s.easy) != CURLM_OK)
        throw std::runtime_error("Cannot schedule native stream connection.");
    s.added = true;
    bool ready = false;
    while (!ready) {
        check();
        int running = 0;
        if (curl_multi_perform(s.multi, &running) != CURLM_OK)
            throw std::runtime_error("Native stream connection failed.");
        int left = 0;
        while (auto* m = curl_multi_info_read(s.multi, &left)) {
            if (m->msg != CURLMSG_DONE)
                continue;
            if (m->data.result != CURLE_OK)
                throw std::runtime_error(
                    "Stream connection failed; check the selected proxy route and TLS trust.");
            ready = true;
        }
        if (!ready)
            curl_multi_poll(s.multi, nullptr, 0, 50, nullptr);
    }
}
StreamConnection::~StreamConnection() = default;
QByteArray StreamConnection::read(std::size_t n, const std::function<void()>& check,
                                  const std::function<void(std::size_t)>& received) {
    if (n > 8 * 1024 * 1024)
        throw std::runtime_error("Stream read exceeds its bound.");
    QByteArray bytes(static_cast<qsizetype>(n), Qt::Uninitialized);
    std::size_t at = 0;
    auto deadline = Clock::now() + std::chrono::seconds(30);
    while (at < n) {
        check();
        std::size_t count = 0;
        const auto r = curl_easy_recv(impl_->easy, bytes.data() + at, n - at, &count);
        if (r == CURLE_AGAIN) {
            wait(check, deadline);
            continue;
        }
        if (r != CURLE_OK || !count)
            throw std::runtime_error("Stream ended before a complete protocol unit; no output published.");
        if (received)
            received(count);
        at += count;
        deadline = Clock::now() + std::chrono::seconds(30);
    }
    return bytes;
}
std::optional<char> StreamConnection::tryByte(const std::function<void()>& check) {
    check();
    char byte = 0;
    std::size_t count = 0;
    const auto result = curl_easy_recv(impl_->easy, &byte, 1, &count);
    if (result == CURLE_AGAIN)
        return {};
    if (result != CURLE_OK || count != 1)
        throw std::runtime_error("Stream ended before a complete protocol unit; no output published.");
    return byte;
}
void StreamConnection::write(const QByteArray& bytes, const std::function<void()>& check) {
    if (bytes.size() > 1024 * 1024)
        throw std::runtime_error("Stream request exceeds its bound.");
    qsizetype at = 0;
    auto deadline = Clock::now() + std::chrono::seconds(30);
    while (at < bytes.size()) {
        check();
        std::size_t sent = 0;
        const auto r = curl_easy_send(impl_->easy, bytes.data() + at, bytes.size() - at, &sent);
        if (r == CURLE_AGAIN) {
            wait(check, deadline);
            continue;
        }
        if (r != CURLE_OK || !sent)
            throw std::runtime_error("Cannot send native stream request.");
        at += sent;
        deadline = Clock::now() + std::chrono::seconds(30);
    }
}
} // namespace maskpilot::network
