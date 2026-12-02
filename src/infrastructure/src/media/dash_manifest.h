#pragma once
#include "live_playlist.h"
#include <string>

namespace maskpilot::live {
struct DashUnit {
    Source source;
    std::int64_t number = 0, startUs = 0, endUs = 0;
    double duration = 0;
};
struct DashTrack {
    std::string id, codec;
    bool audio = false, numbered = false;
    std::int64_t timescale = 1, presentationOffset = 0;
    std::shared_ptr<const Source> initialization;
    std::vector<DashUnit> units;
};
struct DashManifest {
    bool dynamic = false, ended = false;
    std::string period;
    std::int64_t periodStartUs = 0, availabilityStartMs = -1, publishTimeMs = -1;
    int refreshMilliseconds = 1000;
    std::vector<DashTrack> tracks;
};
// Pure bounded metadata interpretation. No clocks, schema resolvers or network calls are hidden here.
DashManifest parseDash(const QByteArray&, const QUrl& origin, const QUrl& base,
                       const std::vector<MediaOriginAccess>& approved, std::int64_t nowMs,
                       const std::vector<std::string>& selected = {});
} // namespace maskpilot::live
