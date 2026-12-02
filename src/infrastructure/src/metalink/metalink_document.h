#pragma once
#include <maskpilot/application/metalink.h>
#include <string_view>

namespace maskpilot::metalink {
void validateOutputRoot(const std::filesystem::path&);
std::vector<DownloadSpec> parse(std::string_view bytes, std::string_view base,
                                const MetalinkInspectionRequest&);
} // namespace maskpilot::metalink
