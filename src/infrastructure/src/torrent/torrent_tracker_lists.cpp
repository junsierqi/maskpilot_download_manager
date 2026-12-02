#include "torrent_tracker_lists.h"
#include "../network/curl_runtime.h"
#include <chrono>
#include <curl/curl.h>
#include <maskpilot/domain/proxy.h>
#include <memory>
#include <stdexcept>

namespace maskpilot::torrent_internal {
namespace {
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
template <class T> void option(CURL* easy, CURLoption key, T value) {
    if (curl_easy_setopt(easy, key, value) != CURLE_OK)
        throw std::runtime_error("Cannot configure Tracker subscription request.");
}
struct Body {
    std::string bytes;
    bool exceeded = false;
};
std::string fetch(const std::string& url, const DownloadSpec& spec, const TransferControl& control,
                  std::stop_token stop, Clock::time_point deadline) {
    network::initializeCurl();
    std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> easy(curl_easy_init(), curl_easy_cleanup);
    std::unique_ptr<CURLM, decltype(&curl_multi_cleanup)> multi(curl_multi_init(), curl_multi_cleanup);
    if (!easy || !multi)
        throw std::runtime_error("Cannot create Tracker subscription request.");
    option(easy.get(), CURLOPT_URL, url.c_str());
    option(easy.get(), CURLOPT_PROTOCOLS_STR, "http,https");
    option(easy.get(), CURLOPT_FOLLOWLOCATION, 0L);
    option(easy.get(), CURLOPT_NOSIGNAL, 1L);
    option(easy.get(), CURLOPT_CONNECTTIMEOUT_MS, 5000L);
    option(easy.get(), CURLOPT_TIMEOUT_MS, 15000L);
    option(easy.get(), CURLOPT_SSL_VERIFYPEER, 1L);
    option(easy.get(), CURLOPT_SSL_VERIFYHOST, 2L);
    option(easy.get(), CURLOPT_PROXY, spec.proxy.c_str());
    option(easy.get(), CURLOPT_NOPROXY, "");
    if (!spec.proxy.empty()) {
        const auto route = parseProxyEndpoint(spec.proxy);
        option(easy.get(), CURLOPT_PROXYTYPE,
               route.type == ProxyType::Socks5 ? CURLPROXY_SOCKS5_HOSTNAME : CURLPROXY_HTTP);
        option(easy.get(), CURLOPT_PROXYUSERNAME, spec.proxyUsername.c_str());
        option(easy.get(), CURLOPT_PROXYPASSWORD, spec.proxyPassword.c_str());
        option(easy.get(), CURLOPT_PROXYAUTH,
               static_cast<long>(CURLAUTH_BASIC | CURLAUTH_DIGEST | CURLAUTH_NTLM));
        // The same HTTP CONNECT route used by BT also owns subscription origin traffic.
        option(easy.get(), CURLOPT_HTTPPROXYTUNNEL, 1L);
    }
    option(easy.get(), CURLOPT_USERAGENT, "MaskPilot");
    option(easy.get(), CURLOPT_ACCEPT_ENCODING, "identity");
    Body body;
    option(
        easy.get(), CURLOPT_WRITEFUNCTION,
        +[](char* data, std::size_t size, std::size_t count, void* context) -> std::size_t {
            auto& target = *static_cast<Body*>(context);
            if (size && count > (65536 - target.bytes.size()) / size) {
                target.exceeded = true;
                return 0;
            }
            const auto length = size * count;
            try {
                target.bytes.append(data, length);
                return length;
            } catch (...) {
                return 0;
            }
        });
    option(easy.get(), CURLOPT_WRITEDATA, &body);
    if (curl_multi_add_handle(multi.get(), easy.get()) != CURLM_OK)
        throw std::runtime_error("Cannot schedule Tracker subscription request.");
    struct Remove {
        CURLM* multi;
        CURL* easy;
        ~Remove() { curl_multi_remove_handle(multi, easy); }
    } remove{multi.get(), easy.get()};
    for (;;) {
        if (stop.stop_requested() || control.pause || control.cancel || control.finish)
            throw std::runtime_error("Tracker subscription request stopped.");
        if (Clock::now() >= deadline)
            throw std::runtime_error("Tracker subscription request timed out.");
        int active = 0;
        if (curl_multi_perform(multi.get(), &active) != CURLM_OK)
            throw std::runtime_error("Tracker subscription scheduling failed.");
        if (!active) {
            int pending = 0;
            while (auto* message = curl_multi_info_read(multi.get(), &pending)) {
                if (message->msg != CURLMSG_DONE || message->easy_handle != easy.get())
                    continue;
                long status = 0;
                curl_easy_getinfo(easy.get(), CURLINFO_RESPONSE_CODE, &status);
                if (message->data.result != CURLE_OK || status != 200 || body.exceeded)
                    throw std::runtime_error("Tracker subscription requires HTTP 200 and a list no larger "
                                             "than 64 KiB. Check TLS, route and source availability.");
                return body.bytes;
            }
            throw std::runtime_error("Tracker subscription ended without a result.");
        }
        int descriptors = 0;
        if (curl_multi_poll(multi.get(), nullptr, 0, 100, &descriptors) != CURLM_OK)
            throw std::runtime_error("Cannot wait for Tracker subscription response.");
    }
}
} // namespace
TrackerLists::TrackerLists(const DownloadSpec& spec, const TransferControl& control)
    : spec_(spec), control_(control) {
    if (const auto error = validateTorrentManagement(spec_.torrent); !error.empty())
        throw std::invalid_argument(error);
    if (const auto error = validateProxy(spec_, true); !error.empty())
        throw std::invalid_argument(error);
    if (parseProxyEndpoint(spec_.proxy).type == ProxyType::Https)
        throw std::invalid_argument(
            "BT Tracker subscriptions require the supported HTTP or SOCKS5 task route.");
    // Only the task's proxy credentials may accompany these unrelated origin requests.
    spec_.cookie.clear();
    spec_.authorization.clear();
    spec_.headers.clear();
    spec_.mediaOrigins.clear();
    spec_.referrer.clear();
}
TrackerLists::~TrackerLists() {
    worker_.request_stop();
    if (worker_.joinable())
        worker_.join();
}
void TrackerLists::start() {
    {
        std::lock_guard lock(mutex_);
        if (busy_)
            return;
    }
    if (worker_.joinable())
        worker_.join();
    {
        std::lock_guard lock(mutex_);
        busy_ = true;
        result_.reset();
    }
    try {
        worker_ = std::jthread([this](std::stop_token stop) {
            TrackerListResult result;
            try {
                const auto deadline = Clock::now() + 15s;
                for (const auto& url : spec_.torrent.trackerSubscriptions) {
                    auto list = parseTorrentTrackerList(fetch(url, spec_, control_, stop, deadline));
                    result.trackers.insert(result.trackers.end(), list.begin(), list.end());
                }
                TorrentOptions policy;
                policy.replaceTrackers = true;
                result.trackers = effectiveTorrentTrackers(policy, {}, result.trackers);
                if (result.trackers.empty())
                    throw std::runtime_error("Tracker subscription returned no usable URLs.");
            } catch (const std::exception& error) {
                result.trackers.clear();
                result.error = error.what();
            }
            std::lock_guard lock(mutex_);
            result_ = std::move(result);
            busy_ = false;
        });
    } catch (...) {
        std::lock_guard lock(mutex_);
        busy_ = false;
        throw;
    }
}
bool TrackerLists::busy() {
    std::lock_guard lock(mutex_);
    return busy_;
}
std::optional<TrackerListResult> TrackerLists::take() {
    std::lock_guard lock(mutex_);
    auto value = std::move(result_);
    result_.reset();
    return value;
}
} // namespace maskpilot::torrent_internal
