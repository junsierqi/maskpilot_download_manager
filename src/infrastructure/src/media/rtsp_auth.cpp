#include "rtsp_auth.h"
#include <QCryptographicHash>
#include <algorithm>
#include <openssl/rand.h>
#include <stdexcept>
namespace maskpilot::rtsp {
namespace {
[[noreturn]] void refused() {
    throw std::runtime_error(
        "Unsupported RTSP authentication challenge; reenter supported source credentials.");
}
bool controls(const QByteArray& s) {
    return std::any_of(s.begin(), s.end(), [](unsigned char c) { return c < 32 || c == 127; });
}
QByteArray quoted(QByteArray s) {
    if (controls(s))
        refused();
    s.replace("\\", "\\\\");
    s.replace("\"", "\\\"");
    return '"' + s + '"';
}
QMap<QByteArray, QByteArray> parameters(QByteArray s) {
    if (s.size() > 8192 || controls(s))
        refused();
    QMap<QByteArray, QByteArray> result;
    qsizetype at = 0;
    while (at < s.size()) {
        while (at < s.size() && (s[at] == ' ' || s[at] == ','))
            ++at;
        if (at == s.size())
            break;
        const auto start = at;
        while (at < s.size() && s[at] != '=' && s[at] != ',' && s[at] != ' ')
            ++at;
        const auto key = s.mid(start, at - start).toLower();
        while (at < s.size() && s[at] == ' ')
            ++at;
        if (key.isEmpty() || at == s.size() || s[at++] != '=' || result.contains(key) || result.size() >= 32)
            refused();
        while (at < s.size() && s[at] == ' ')
            ++at;
        QByteArray v;
        if (at < s.size() && s[at] == '"') {
            ++at;
            bool closed = false;
            while (at < s.size()) {
                char c = s[at++];
                if (c == '"') {
                    closed = true;
                    break;
                }
                if (c == '\\') {
                    if (at == s.size())
                        refused();
                    c = s[at++];
                }
                v += c;
            }
            if (!closed)
                refused();
            while (at < s.size() && s[at] == ' ')
                ++at;
            if (at < s.size() && s[at] != ',')
                refused();
        } else {
            const auto from = at;
            while (at < s.size() && s[at] != ',')
                ++at;
            v = s.mid(from, at - from).trimmed();
        }
        result.insert(key, v);
    }
    return result;
}
} // namespace
Credentials credentials(const std::string& authorization) {
    if (authorization.empty())
        return {};
    if (authorization.size() > 16384 || !authorization.starts_with("Basic "))
        refused();
    const auto raw = QByteArray::fromBase64Encoding(QByteArray::fromStdString(authorization.substr(6)),
                                                    QByteArray::AbortOnBase64DecodingErrors);
    if (!raw || raw.decoded.size() > 8192 || controls(raw.decoded))
        refused();
    const auto colon = raw.decoded.indexOf(':');
    if (colon < 1 || colon > 1024)
        refused();
    return {raw.decoded.left(colon), raw.decoded.mid(colon + 1)};
}
Authentication::Authentication(Credentials c) : credentials_(std::move(c)) {}
void Authentication::challenge(const QList<QByteArray>& values) {
    if (credentials_.username.isEmpty() || values.size() > 8)
        refused();
    std::optional<QByteArray> basic;
    for (const auto& raw : values) {
        const auto space = raw.indexOf(' ');
        if (space < 1)
            continue;
        const auto scheme = raw.left(space).toLower();
        if (scheme == "basic") {
            basic = raw;
            continue;
        }
        if (scheme != "digest")
            continue;
        auto fields = parameters(raw.mid(space + 1));
        const auto algorithm = fields.value("algorithm", "MD5").toUpper();
        if (!fields.contains("realm") || fields.value("nonce").isEmpty() ||
            fields.value("userhash").toLower() == "true")
            continue;
        if (algorithm != "MD5" && algorithm != "MD5-SESS" && algorithm != "SHA-256" &&
            algorithm != "SHA-256-SESS")
            continue;
        const auto qop = fields.value("qop").toLower();
        if (!qop.isEmpty()) {
            bool auth = false;
            for (const auto& v : qop.split(','))
                auth |= v.trimmed() == "auth";
            if (!auth)
                continue;
        }
        fields.insert("algorithm", algorithm);
        fields_ = std::move(fields);
        scheme_ = "digest";
        nonceCount_ = 0;
        return;
    }
    if (basic) {
        (void)parameters(basic->mid(basic->indexOf(' ') + 1));
        scheme_ = "basic";
        fields_.clear();
        return;
    }
    refused();
}
QByteArray Authentication::header(const QByteArray& method, const QByteArray& uri) {
    if (scheme_.isEmpty())
        return {};
    if (scheme_ == "basic")
        return "Basic " + (credentials_.username + ':' + credentials_.password).toBase64();
    if (controls(method) || controls(uri) || ++nonceCount_ > 1000000)
        refused();
    const auto algorithm = fields_["algorithm"];
    const auto type = algorithm.startsWith("SHA-256") ? QCryptographicHash::Sha256 : QCryptographicHash::Md5;
    const auto hash = [&](const QByteArray& b) { return QCryptographicHash::hash(b, type).toHex(); };
    QByteArray entropy(16, Qt::Uninitialized);
    if (RAND_bytes(reinterpret_cast<unsigned char*>(entropy.data()), 16) != 1)
        refused();
    const auto cnonce = entropy.toHex(), nonce = fields_["nonce"], realm = fields_["realm"];
    const auto nc = QByteArray::number(nonceCount_, 16).rightJustified(8, '0');
    auto h1 = hash(credentials_.username + ':' + realm + ':' + credentials_.password);
    if (algorithm.endsWith("-SESS"))
        h1 = hash(h1 + ':' + nonce + ':' + cnonce);
    const auto h2 = hash(method + ':' + uri);
    const bool qop = !fields_.value("qop").isEmpty();
    const auto response =
        hash(h1 + ':' + nonce + ':' + (qop ? nc + ':' + cnonce + ":auth:" : QByteArray{}) + h2);
    QByteArray out = "Digest username=" + quoted(credentials_.username) + ", realm=" + quoted(realm) +
                     ", nonce=" + quoted(nonce) + ", uri=" + quoted(uri) + ", response=" + quoted(response) +
                     ", algorithm=" + algorithm;
    if (fields_.contains("opaque"))
        out += ", opaque=" + quoted(fields_["opaque"]);
    if (qop)
        out += ", qop=auth, nc=" + nc + ", cnonce=" + quoted(cnonce);
    else if (algorithm.endsWith("-SESS"))
        out += ", cnonce=" + quoted(cnonce);
    return out;
}
} // namespace maskpilot::rtsp
