#pragma once
#include <maskpilot/application/ports.h>
#include <mutex>
#include <optional>
#include <thread>

namespace maskpilot::torrent_internal {
struct TrackerListResult {
    std::vector<std::string> trackers;
    std::string error;
};
// Task-owned asynchronous metadata requests. The task's route never changes.
class TrackerLists {
    DownloadSpec spec_;
    const TransferControl& control_;
    std::mutex mutex_;
    bool busy_ = false;
    std::optional<TrackerListResult> result_;
    std::jthread worker_;

  public:
    TrackerLists(const DownloadSpec&, const TransferControl&);
    ~TrackerLists();
    void start();
    bool busy();
    std::optional<TrackerListResult> take();
};
} // namespace maskpilot::torrent_internal
