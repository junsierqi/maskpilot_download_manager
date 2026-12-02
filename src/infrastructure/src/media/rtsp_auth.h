#pragma once
#include <QByteArray>
#include <QList>
#include <QMap>
#include <cstdint>
#include <optional>
#include <string>
namespace maskpilot::rtsp {
struct Credentials {
    QByteArray username, password;
};
Credentials credentials(const std::string& authorization);
class Authentication {
    Credentials credentials_;
    QByteArray scheme_;
    QMap<QByteArray, QByteArray> fields_;
    std::uint32_t nonceCount_ = 0;

  public:
    explicit Authentication(Credentials);
    void challenge(const QList<QByteArray>&);
    QByteArray header(const QByteArray& method, const QByteArray& uri);
};
} // namespace maskpilot::rtsp
