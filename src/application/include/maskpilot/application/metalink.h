#pragma once
#include <functional>
#include <maskpilot/domain/task.h>
#include <stop_token>

namespace maskpilot {
inline constexpr std::size_t maxMetalinkBytes = 4 * 1024 * 1024;
inline constexpr std::size_t maxMetalinkFiles = 1000;
struct MetalinkInspectionRequest {
    std::string source;
    std::filesystem::path directory;
    DownloadSpec defaults;
};
using MetalinkInspectionFunction =
    std::function<std::vector<DownloadSpec>(const MetalinkInspectionRequest&, std::stop_token)>;
} // namespace maskpilot
