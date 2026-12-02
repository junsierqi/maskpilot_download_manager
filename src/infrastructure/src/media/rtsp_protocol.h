#pragma once
#include <QByteArray>
#include <QUrl>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <vector>
namespace maskpilot::rtsp {
enum class Codec { Avc, Aac, PcmA, PcmU };
struct Track {
    Codec codec = Codec::Avc;
    unsigned payload = 96, channel = 0;
    int frequency = 90000;
    QUrl control;
    QByteArray sps, pps, configuration;
    std::optional<std::uint32_t> playClock;
};
struct Description {
    QUrl aggregate;
    std::vector<Track> tracks;
};
QUrl resolve(const QUrl& origin, const QUrl& base, const QByteArray& reference);
Description describe(const QByteArray&, const QUrl& source, const QByteArray& contentBase);
void playClocks(Description&, const QByteArray& rtpInfo, const QUrl& source);
class Assembly {
    struct Impl;
    std::unique_ptr<Impl> impl_;

  public:
    Assembly(std::vector<Track>, std::function<bool(const QByteArray&, bool)> sink);
    ~Assembly();
    void packet(unsigned channel, const QByteArray&);
    bool ended() const;
    void finish(bool naturalEnd) const;
};
} // namespace maskpilot::rtsp
