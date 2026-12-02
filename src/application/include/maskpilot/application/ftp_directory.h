#pragma once
#include <functional>
#include <maskpilot/domain/task.h>
#include <stop_token>

namespace maskpilot {
inline constexpr std::size_t maxFtpDirectoryFiles = 1000;
inline constexpr std::size_t maxFtpDirectoryListingBytes = 1024 * 1024;
struct FtpDirectoryEntry {
    std::string name;
    bool directory = false;
    std::int64_t size = 0;
};
// Strict machine-readable listings only. Never infer file types from localized LIST text.
std::vector<FtpDirectoryEntry> parseFtpDirectoryListing(std::string_view listing);
void validateFtpDirectoryRequest(const DownloadSpec&);
using FtpDirectoryInspectionFunction =
    std::function<std::vector<DownloadSpec>(const DownloadSpec&, std::stop_token)>;
} // namespace maskpilot
