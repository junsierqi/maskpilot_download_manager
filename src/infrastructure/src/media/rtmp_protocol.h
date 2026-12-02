#pragma once
#include <QByteArray>
#include <QVariant>
#include <cstdint>
#include <functional>
#include <map>

namespace maskpilot::rtmp {
constexpr std::uint32_t maxMessage = 8 * 1024 * 1024;
struct Message {
    std::uint32_t timestamp = 0, stream = 0;
    unsigned type = 0;
    QByteArray body;
};
// Exact reads retain wire-level payload credit and cancellation ownership in the caller.
using Reader = std::function<QByteArray(std::size_t, bool)>;
class Decoder {
    struct Channel {
        bool initialized = false, extended = false;
        std::uint32_t timestamp = 0, delta = 0, length = 0, stream = 0, extendedStamp = 0;
        unsigned type = 0;
        QByteArray body;
    };
    std::map<unsigned, Channel> channels_;
    std::uint32_t chunkSize_ = 128;
    std::size_t buffered_ = 0;

  public:
    Message next(const Reader&);
    void chunkSize(std::uint32_t);
    void abort(unsigned);
};
std::uint32_t number(const QByteArray&, qsizetype at, int bytes = 4);
QByteArray integer(std::uint32_t, int bytes = 4);
QByteArray encode(const Message&, unsigned channel = 3);
QByteArray amf(const QVariant&);
QVariantList command(const QByteArray&);
QByteArray flvTag(const Message&, std::uint32_t timestamp);
} // namespace maskpilot::rtmp
