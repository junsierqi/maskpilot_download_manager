#include "dash_recording.h"
#include "dash_manifest.h"
#include "live_assembly.h"
#include "live_session.h"
#include <QDateTime>
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <thread>

namespace maskpilot::live {
void recordDash(const DownloadSpec& spec, TransferControl&, Recording& record, Http& http,
                Assembly& assembly) {
    requireMuxer(spec.mediaMuxer); // No manifest/source contact when local packaging is unavailable.
    const QUrl origin(QString::fromUtf8(spec.url), QUrl::StrictMode);
    auto manifestUrl = origin;
    using Clock = std::chrono::steady_clock;
    auto lastUnit = Clock::now();
    std::optional<DashManifest> identity;
    std::optional<std::int64_t> nextMain, audioEnd;
    std::array<std::optional<std::int64_t>, 2> nextNumber;
    std::array<std::int64_t, 2> observedEnd{-1, -1};
    std::array<QByteArray, 2> initialization;
    std::array<Source, 2> initializationSource;
    std::vector<std::string> selected;
    std::int64_t publishTime = -1;
    constexpr std::int64_t packetTolerance = 50000;
    const auto fetch = [&](const Source& source, QByteArray& bytes, std::int64_t bound) {
        auto target = source.url;
        const bool complete = http.get(
            target,
            [&](const QByteArray& block) {
                if (bytes.size() + block.size() > record.remaining())
                    return false;
                bytes += block;
                return true;
            },
            true, source.range ? std::min(source.range->length, bound) : bound, source.range);
        if (complete && bytes.isEmpty())
            throw std::runtime_error("DASH returned an empty complete media unit.");
        return complete;
    };
    while (!record.ended()) {
        record.check();
        QByteArray xml;
        if (!http.get(
                manifestUrl,
                [&](const QByteArray& data) {
                    xml += data;
                    return true;
                },
                false, 1024 * 1024))
            return;
        auto manifest = parseDash(xml, origin, manifestUrl, spec.mediaOrigins,
                                  QDateTime::currentMSecsSinceEpoch(), selected);
        if (!identity) {
            identity = manifest;
            for (const auto& track : manifest.tracks)
                selected.push_back(track.id);
        } else {
            if (manifest.period != identity->period || manifest.periodStartUs != identity->periodStartUs ||
                (manifest.dynamic && manifest.availabilityStartMs != identity->availabilityStartMs) ||
                manifest.tracks.size() != identity->tracks.size())
                throw std::runtime_error("DASH period, clock or track set changed during recording.");
            for (std::size_t index = 0; index < manifest.tracks.size(); ++index) {
                const auto& before = identity->tracks[index];
                const auto& after = manifest.tracks[index];
                if (before.id != after.id || before.audio != after.audio || before.codec != after.codec ||
                    before.timescale != after.timescale ||
                    before.presentationOffset != after.presentationOffset)
                    throw std::runtime_error("DASH representation identity or timestamp scale changed.");
            }
        }
        if (manifest.publishTimeMs >= 0) {
            if (manifest.publishTimeMs < publishTime)
                throw std::runtime_error("DASH publication clock rolled back.");
            publishTime = manifest.publishTimeMs;
        }
        for (std::size_t track = 0; track < manifest.tracks.size(); ++track) {
            const auto& units = manifest.tracks[track].units;
            if (!units.empty()) {
                if (observedEnd[track] >= 0 && units.back().endUs < observedEnd[track])
                    throw std::runtime_error("DASH media window rolled back.");
                observedEnd[track] = units.back().endUs;
            }
        }
        const auto& main = manifest.tracks[0].units;
        if (!nextMain && !main.empty())
            nextMain = main[manifest.ended ? 0 : (main.size() > 3 ? main.size() - 3 : 0)].startUs;
        bool waitingForAudio = false;
        for (const auto& unit : main) {
            if (unit.endUs <= *nextMain)
                continue;
            if (std::abs(unit.startUs - *nextMain) > 1)
                throw std::runtime_error("DASH media skipped, overlapped or reset its recording cursor.");
            record.check();
            if (record.ended())
                return;
            std::array<std::vector<const DashUnit*>, 2> group;
            group[0].push_back(&unit);
            auto covered = audioEnd.value_or(unit.startUs);
            if (manifest.tracks.size() == 2) {
                const auto& audio = manifest.tracks[1].units;
                for (const auto& candidate : audio) {
                    if (covered >= unit.endUs - packetTolerance)
                        break;
                    if (candidate.endUs <= covered)
                        continue;
                    if ((!audioEnd && group[1].empty() &&
                         std::abs(candidate.startUs - unit.startUs) > packetTolerance) ||
                        ((audioEnd || !group[1].empty()) && std::abs(candidate.startUs - covered) > 1))
                        throw std::runtime_error(
                            "DASH audio does not align with the continuous video window.");
                    group[1].push_back(&candidate);
                    covered = candidate.endUs;
                }
                if (covered < unit.endUs - packetTolerance) {
                    if (manifest.ended)
                        throw std::runtime_error("DASH ended without the required complete audio.");
                    waitingForAudio = true;
                    break;
                }
            }
            if (!assembly.hasRoom(0, group[0].size()) || !assembly.hasRoom(1, group[1].size()))
                return;
            struct Complete {
                int track;
                const DashUnit* unit;
                QByteArray bytes;
            };
            std::vector<Complete> complete;
            std::array<bool, 2> newInitialization{false, false};
            std::int64_t bytes = 0;
            for (std::size_t track = 0; track < manifest.tracks.size(); ++track) {
                if (group[track].empty())
                    continue;
                const auto& map = *manifest.tracks[track].initialization;
                if (initialization[track].isEmpty() || map.url != initializationSource[track].url ||
                    map.range != initializationSource[track].range) {
                    QByteArray content;
                    if (!fetch(map, content, 4 * 1024 * 1024))
                        return;
                    if (!initialization[track].isEmpty() && initialization[track] != content)
                        throw std::runtime_error("DASH initialization changed its media identity.");
                    initialization[track] = std::move(content);
                    initializationSource[track] = map;
                    newInitialization[track] = true;
                    bytes += initialization[track].size();
                }
                auto number = nextNumber[track];
                for (const auto* entry : group[track]) {
                    if (manifest.tracks[track].numbered && number && entry->number != *number)
                        throw std::runtime_error("DASH numbered segment sequence skipped or reset.");
                    number = entry->number + 1;
                    QByteArray content;
                    if (!fetch(entry->source, content, 32 * 1024 * 1024))
                        return;
                    bytes += content.size();
                    if (bytes > 64 * 1024 * 1024)
                        throw std::runtime_error("An aligned DASH media group exceeds 64 MiB.");
                    complete.push_back({static_cast<int>(track), entry, std::move(content)});
                }
            }
            if (bytes > record.remaining())
                return;
            for (const auto& entry : complete) {
                MediaSegment segment;
                segment.source = entry.unit->source;
                segment.initialization = manifest.tracks[entry.track].initialization;
                segment.duration = entry.unit->duration;
                segment.programTimeMs = entry.unit->startUs / 1000;
                assembly.append(entry.track, segment, entry.bytes, initialization[entry.track]);
                if (newInitialization[entry.track]) {
                    record.append(initialization[entry.track], false);
                    newInitialization[entry.track] = false;
                }
                record.append(entry.bytes);
                nextNumber[entry.track] = entry.unit->number + 1;
            }
            nextMain = unit.endUs;
            if (manifest.tracks.size() == 2)
                audioEnd = covered;
            lastUnit = Clock::now();
        }
        if (manifest.ended && !waitingForAudio)
            return;
        if (Clock::now() - lastUnit >
            std::chrono::milliseconds(std::max(30000, manifest.refreshMilliseconds * 3)))
            throw std::runtime_error(
                "DASH stalled without complete aligned media. Check source and system clock.");
        const auto refresh = Clock::now() + std::chrono::milliseconds(manifest.refreshMilliseconds);
        while (Clock::now() < refresh && !record.ended()) {
            record.check();
            record.progress();
            std::this_thread::sleep_for(std::chrono::milliseconds(25));
        }
    }
}
} // namespace maskpilot::live
