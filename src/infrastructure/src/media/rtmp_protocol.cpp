#include "rtmp_protocol.h"
#include <QtEndian>
#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace maskpilot::rtmp {
namespace {
[[noreturn]] void invalid() { throw std::runtime_error("Unsupported or malformed RTMP message."); }
struct AmfReader {
    const QByteArray& bytes;
    qsizetype pos = 0;
    unsigned nodes = 0;
    QByteArray take(qsizetype n) {
        if (n < 0 || n > bytes.size() - pos)
            invalid();
        const auto v = bytes.mid(pos, n);
        pos += n;
        return v;
    }
    std::uint32_t uint(int n) { return number(take(n), 0, n); }
    QString string(int n = 2) {
        const auto size = uint(n);
        if (size > 65536)
            invalid();
        const auto raw = take(size);
        const auto text = QString::fromUtf8(raw);
        if (text.toUtf8() != raw || text.contains(QChar(0)))
            invalid();
        return text;
    }
    QVariant value(unsigned depth = 0) {
        if (depth > 16 || ++nodes > 4096)
            invalid();
        switch (uint(1)) {
        case 0: {
            const auto raw = take(8);
            const auto v = std::bit_cast<double>(qFromBigEndian<quint64>(raw.constData()));
            if (!std::isfinite(v))
                invalid();
            return v;
        }
        case 1: {
            const auto n = uint(1);
            if (n > 1)
                invalid();
            return bool(n);
        }
        case 2:
            return string();
        case 3:
        case 8: {
            if (static_cast<unsigned char>(bytes[pos - 1]) == 8)
                (void)uint(4);
            QVariantMap map;
            for (;;) {
                const auto key = string();
                if (key.isEmpty() && pos < bytes.size() && bytes[pos] == 9) {
                    ++pos;
                    return map;
                }
                if (map.contains(key))
                    invalid();
                map.insert(key, value(depth + 1));
            }
        }
        case 5:
        case 6:
            return QVariant{};
        case 10: {
            const auto n = uint(4);
            if (n > 4096 - nodes)
                invalid();
            QVariantList list;
            for (unsigned i = 0; i < n; ++i)
                list.append(value(depth + 1));
            return list;
        }
        case 11:
            take(10);
            return QVariant{};
        case 12:
            return string(4);
        default:
            invalid();
        }
    }
};
} // namespace
std::uint32_t number(const QByteArray& b, qsizetype at, int n) {
    if (n < 1 || n > 4 || at < 0 || at > b.size() - n)
        invalid();
    std::uint32_t v = 0;
    for (int i = 0; i < n; ++i)
        v = (v << 8) | static_cast<unsigned char>(b[at + i]);
    return v;
}
QByteArray integer(std::uint32_t n, int bytes) {
    QByteArray b(bytes, Qt::Uninitialized);
    for (int i = bytes - 1; i >= 0; --i) {
        b[i] = static_cast<char>(n);
        n >>= 8;
    }
    return b;
}
void Decoder::chunkSize(std::uint32_t n) {
    if (!n || n > 1024 * 1024)
        invalid();
    chunkSize_ = n;
}
void Decoder::abort(unsigned id) {
    if (auto i = channels_.find(id); i != channels_.end()) {
        buffered_ -= i->second.body.size();
        i->second.body.clear();
    }
}
Message Decoder::next(const Reader& read) {
    // Bound CPU even when a peer interleaves tiny incomplete streams.
    for (unsigned chunks = 0; chunks < 131072; ++chunks) {
        const auto basic = number(read(1, false), 0, 1);
        const auto fmt = basic >> 6;
        unsigned id = basic & 63;
        if (id == 0)
            id = 64 + number(read(1, false), 0, 1);
        else if (id == 1) {
            const auto b = read(2, false);
            id = 64 + number(b, 0, 1) + 256 * number(b, 1, 1);
        }
        if (!channels_.contains(id) && channels_.size() >= 64)
            invalid();
        auto& c = channels_[id];
        const bool ongoing = !c.body.isEmpty();
        if (fmt != 3 && ongoing)
            invalid();
        if (fmt && !c.initialized)
            invalid();
        std::uint32_t stamp = 0;
        if (fmt <= 2) {
            stamp = number(read(3, false), 0, 3);
            c.extended = stamp == 0xffffff;
            if (fmt <= 1) {
                const auto h = read(4, false);
                c.length = number(h, 0, 3);
                c.type = number(h, 3, 1);
                if (!c.length || c.length > maxMessage)
                    invalid();
            }
            if (fmt == 0) {
                const auto h = read(4, false);
                c.stream =
                    number(h, 3, 1) << 24 | number(h, 2, 1) << 16 | number(h, 1, 1) << 8 | number(h, 0, 1);
            }
            if (c.extended)
                stamp = number(read(4, false), 0);
            c.extendedStamp = stamp;
            c.delta = fmt ? stamp : 0;
            c.timestamp = fmt ? c.timestamp + stamp : stamp;
            c.initialized = true;
        } else {
            if (c.extended && number(read(4, false), 0) != c.extendedStamp)
                invalid();
            if (!ongoing)
                c.timestamp += c.delta;
        }
        const auto amount =
            std::min<std::uint32_t>(chunkSize_, c.length - static_cast<std::uint32_t>(c.body.size()));
        if (amount > 16 * 1024 * 1024 - buffered_)
            invalid();
        const auto bytes = read(amount, c.type == 8 || c.type == 9 || c.type == 22);
        if (bytes.size() != amount)
            invalid();
        c.body += bytes;
        buffered_ += amount;
        if (c.body.size() == c.length) {
            Message m{c.timestamp, c.stream, c.type, std::move(c.body)};
            c.body.clear();
            buffered_ -= m.body.size();
            return m;
        }
    }
    invalid();
}
QByteArray encode(const Message& m, unsigned channel) {
    if (channel < 2 || channel > 63 || m.body.isEmpty() || m.body.size() > maxMessage)
        invalid();
    QByteArray out;
    const auto stamp = std::min(m.timestamp, 0xffffffu);
    out += char(channel);
    out += integer(stamp, 3);
    out += integer(static_cast<std::uint32_t>(m.body.size()), 3);
    out += char(m.type);
    auto stream = integer(m.stream);
    std::reverse(stream.begin(), stream.end());
    out += stream;
    if (stamp == 0xffffffu)
        out += integer(m.timestamp);
    for (qsizetype at = 0; at < m.body.size();) {
        const auto n = std::min<qsizetype>(128, m.body.size() - at);
        out += m.body.mid(at, n);
        at += n;
        if (at < m.body.size()) {
            out += char(0xc0 | channel);
            if (stamp == 0xffffffu)
                out += integer(m.timestamp);
        }
    }
    return out;
}
QByteArray amf(const QVariant& v) {
    if (!v.isValid() || v.isNull())
        return QByteArray(1, 5);
    if (v.metaType().id() == QMetaType::QString) {
        const auto s = v.toString().toUtf8();
        if (s.size() > 65535)
            invalid();
        return QByteArray(1, 2) + integer(s.size(), 2) + s;
    }
    if (v.metaType().id() == QMetaType::Bool)
        return QByteArray(1, 1) + char(v.toBool());
    if (v.metaType().id() == QMetaType::QVariantMap) {
        QByteArray b(1, 3);
        const auto map = v.toMap();
        for (auto i = map.begin(); i != map.end(); ++i) {
            const auto key = i.key().toUtf8();
            if (key.size() > 65535)
                invalid();
            b += integer(key.size(), 2) + key + amf(i.value());
        }
        return b + QByteArray::fromHex("000009");
    }
    bool ok = false;
    const auto n = v.toDouble(&ok);
    if (!ok || !std::isfinite(n))
        invalid();
    const auto bits = qToBigEndian(std::bit_cast<quint64>(n));
    return QByteArray(1, 0) + QByteArray(reinterpret_cast<const char*>(&bits), 8);
}
QVariantList command(const QByteArray& b) {
    if (b.size() > 256 * 1024)
        invalid();
    AmfReader r{b};
    QVariantList values;
    while (r.pos < b.size())
        values.append(r.value());
    return values;
}
QByteArray flvTag(const Message& m, std::uint32_t time) {
    if ((m.type != 8 && m.type != 9 && m.type != 18) || m.body.size() > maxMessage)
        invalid();
    return QByteArray(1, char(m.type)) + integer(m.body.size(), 3) + integer(time & 0xffffff, 3) +
           char(time >> 24) + QByteArray(3, 0) + m.body + integer(m.body.size() + 11);
}
} // namespace maskpilot::rtmp
