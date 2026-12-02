#include "stream_session.h"
#include <stdexcept>
#include <thread>
namespace maskpilot::live {
using Clock = std::chrono::steady_clock;
StreamSession::StreamSession(const QUrl& endpoint, const DownloadSpec& spec, TransferControl& control,
                             Recording& recording)
    : control_(control), recording_(recording), connection_(endpoint, spec, [&] { check(); }) {}
void StreamSession::check() {
    recording_.check();
    if (recording_.ended())
        throw StreamBoundary{};
    if (deadline_ && Clock::now() >= *deadline_)
        throw std::runtime_error("Native stream protocol response timed out.");
    recording_.progress();
}
QByteArray StreamSession::read(std::size_t n, bool payload,
                               const std::function<void(std::size_t)>& observed) {
    return connection_.read(
        n, [&] { check(); },
        [&](std::size_t got) {
            if (observed)
                observed(got);
            if (payload && control_.payloadBudget && control_.payloadBudget->accept(got) != got)
                throw Interrupted{};
            rateBytes_ += got;
            for (;;) {
                const auto limit = control_.speedLimit.load();
                if (limit <= 0) {
                    rateAt_ = Clock::now();
                    rateBytes_ = 0;
                    break;
                }
                if (std::chrono::duration<double>(Clock::now() - rateAt_).count() * limit >= rateBytes_)
                    break;
                check();
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
            if (Clock::now() - rateAt_ >= std::chrono::seconds(1)) {
                rateAt_ = Clock::now();
                rateBytes_ = 0;
            }
        });
}
std::optional<char> StreamSession::tryByte() {
    return connection_.tryByte([&] { check(); });
}
void StreamSession::write(const QByteArray& bytes) {
    connection_.write(bytes, [&] { check(); });
}
void StreamSession::closingWrite(const QByteArray& bytes) noexcept {
    if (bytes.size() > 8192 || control_.pause || control_.cancel)
        return;
    const auto until = Clock::now() + std::chrono::milliseconds(250);
    try {
        connection_.write(bytes, [&] {
            recording_.check();
            if (Clock::now() > until)
                throw StreamBoundary{};
        });
    } catch (...) {
    }
}
} // namespace maskpilot::live
