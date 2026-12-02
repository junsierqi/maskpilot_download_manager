#pragma once
#include <QByteArray>
#include <QUrl>
#include <functional>
#include <maskpilot/application/ports.h>
#include <memory>
#include <optional>
namespace maskpilot::network {
// Worker-owned native TCP/TLS tunnel. The caller owns control and payload classification.
class StreamConnection {
    struct Impl;
    std::unique_ptr<Impl> impl_;

  public:
    StreamConnection(const QUrl&, const DownloadSpec&, const std::function<void()>& check);
    ~StreamConnection();
    StreamConnection(const StreamConnection&) = delete;
    StreamConnection& operator=(const StreamConnection&) = delete;
    QByteArray read(std::size_t, const std::function<void()>& check,
                    const std::function<void(std::size_t)>& received = {});
    std::optional<char> tryByte(const std::function<void()>& check);
    void write(const QByteArray&, const std::function<void()>& check);
};
} // namespace maskpilot::network
