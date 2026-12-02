#pragma once
#include "../network/stream_connection.h"
#include "live_session.h"
#include <chrono>
#include <optional>
namespace maskpilot::live {
struct StreamBoundary {};
// Shared received-byte policy for the native binary live protocols.
class StreamSession {
    TransferControl& control_;
    Recording& recording_;
    std::chrono::steady_clock::time_point rateAt_ = std::chrono::steady_clock::now();
    std::int64_t rateBytes_ = 0;
    std::optional<std::chrono::steady_clock::time_point> deadline_;
    // Connection setup calls check(); every state member above must already exist.
    network::StreamConnection connection_;

  public:
    StreamSession(const QUrl&, const DownloadSpec&, TransferControl&, Recording&);
    void check();
    void deadline(std::optional<std::chrono::steady_clock::time_point> value) { deadline_ = value; }
    QByteArray read(std::size_t, bool payload = false, const std::function<void(std::size_t)>& observed = {});
    std::optional<char> tryByte();
    void write(const QByteArray&);
    void closingWrite(const QByteArray&) noexcept;
};
} // namespace maskpilot::live
