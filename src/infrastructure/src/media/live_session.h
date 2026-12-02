#pragma once
#include "live_playlist.h"
#include <chrono>
#include <cstdio>
#include <maskpilot/infrastructure/adapters.h>

namespace maskpilot::live {
struct Interrupted {};
// Shared native controls and received-unit accounting; protocol coordinators never publish files.
class Recording {
    using Clock = std::chrono::steady_clock;
    const Task& task_;
    TransferControl& control_;
    const std::function<void(TransferEvent)>& callback_;
    Clock::time_point started_ = Clock::now(), notified_ = started_;
    FILE* file_ = nullptr;
    std::int64_t written_ = 0;
    bool media_ = false;

  public:
    Recording(const Task&, TransferControl&, const std::function<void(TransferEvent)>&);
    ~Recording();
    bool ended() const;
    void check() const;
    void open(const std::filesystem::path&);
    std::int64_t remaining() const;
    bool append(const QByteArray&, bool media = true);
    void progress(bool force = false);
    void close();
    std::int64_t size() const;
    void useProcessedSize(std::int64_t);
};
class Http {
    const DownloadSpec& spec_;
    TransferControl& control_;
    Recording& recording_;
    QUrl origin_;

  public:
    Http(const DownloadSpec&, TransferControl&, Recording&);
    // false is a deliberate recording boundary, never a successful partial response.
    bool get(QUrl&, const std::function<bool(const QByteArray&)>&, bool media, std::int64_t bodyLimit,
             const std::optional<ByteRange>& range = {});
};
} // namespace maskpilot::live
