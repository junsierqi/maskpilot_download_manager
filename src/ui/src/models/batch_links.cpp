#include "batch_links.h"
#include <QRegularExpression>
#include <QSet>
#include <QUrl>
#include <algorithm>
#include <maskpilot/domain/ed2k.h>
#include <stdexcept>

namespace maskpilot::ui {
QString normalizedDownloadSource(QString text) {
    text = text.trimmed();
    const auto colon = text.indexOf(':');
    if (colon <= 0)
        return {};
    const auto scheme = text.left(colon).toLower();
    if (!QStringList{"http", "https", "ftp", "ftps", "sftp", "magnet", "ed2k", "torrent"}.contains(scheme))
        return {};
    text.replace(0, colon, scheme);
    return text;
}

BatchLinks parseBatchLinks(const QString& text, bool chinese) {
    const auto t = [chinese](const char* en, const char* zh) { return QString::fromUtf8(chinese ? zh : en); };
    BatchLinks result;
    if (text.size() > maxBatchInputBytes || text.toUtf8().size() > maxBatchInputBytes ||
        text.count('\n') >= maxBatchInputLines) {
        result.rejected = true;
        result.issues << t("Input exceeds 4 MiB or 10000 lines.", "输入超过 4 MiB 或 10000 行。");
        return result;
    }
    QSet<QString> seen;
    const QRegularExpression token(
        R"((?:https?|ftps?|sftp)://[^\s<>"']+|magnet:\?[^\s<>"']+|ed2k://[^\s<>"']+|torrent:[^\s<>"']+)",
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpression range(R"(\{(\d+)\.\.(\d+)\})");
    qsizetype lineNumber = 0;
    auto issue = [&](const QString& message) {
        if (result.issues.size() < 100)
            result.issues << t("Line %1: %2", "第 %1 行：%2").arg(lineNumber).arg(message);
    };
    auto append = [&](QString candidate) {
        candidate = normalizedDownloadSource(std::move(candidate));
        if (candidate.isEmpty()) {
            issue(t("No supported source was found.", "未找到支持的下载来源。"));
            return;
        }
        const bool ed2k = candidate.startsWith("ed2k:");
        bool valid = candidate.size() <= (ed2k ? static_cast<qsizetype>(maxEd2kLinkBytes) : 32768) &&
                     std::none_of(candidate.begin(), candidate.end(),
                                  [](QChar ch) { return ch.unicode() < 0x20 || ch.unicode() == 0x7f; });
        if (ed2k) {
            try {
                parseEd2kFileLink(candidate.toStdString());
            } catch (const std::invalid_argument&) {
                valid = false;
            }
        } else if (!candidate.startsWith("torrent:")) {
            const QUrl url(candidate, QUrl::StrictMode);
            valid = valid && url.isValid() &&
                    (candidate.startsWith("magnet:?") || (!url.host().isEmpty() && url.userInfo().isEmpty()));
        }
        if (!valid) {
            issue(t("Invalid source or embedded login; use Edit to supply request settings.",
                    "来源无效或地址包含登录信息；请通过编辑填写请求设置。"));
            return;
        }
        if (seen.contains(candidate)) {
            ++result.duplicates;
            return;
        }
        if (result.links.size() >= 1000) {
            result.rejected = true;
            return;
        }
        seen.insert(candidate);
        result.links << candidate;
    };
    for (auto line : text.split('\n')) {
        ++lineNumber;
        line = line.trimmed();
        if (line.isEmpty())
            continue;
        const auto match = range.match(line);
        if (match.hasMatch()) {
            bool firstOk = false, lastOk = false;
            const auto first = match.captured(1).toULongLong(&firstOk);
            const auto last = match.captured(2).toULongLong(&lastOk);
            if (!firstOk || !lastOk || last < first || last - first >= 1000 ||
                match.captured(1).size() > 18 || match.captured(2).size() > 18 ||
                range.match(line, match.capturedEnd()).hasMatch()) {
                issue(t("Invalid numeric template; use one ascending range of at most 1000 values.",
                        "数字模板无效；请使用单个递增范围，最多 1000 个值。"));
                continue;
            }
            for (qulonglong offset = 0; offset <= last - first; ++offset) {
                auto expanded = line;
                expanded.replace(
                    match.capturedStart(), match.capturedLength(),
                    QString::number(first + offset).rightJustified(match.captured(1).size(), '0'));
                append(std::move(expanded));
                if (result.rejected)
                    break;
            }
        } else if (!normalizedDownloadSource(line).isEmpty() &&
                   (line.startsWith("ed2k:", Qt::CaseInsensitive) ||
                    line.startsWith("torrent:", Qt::CaseInsensitive))) {
            append(line);
        } else {
            auto matches = token.globalMatch(line);
            bool found = false;
            while (matches.hasNext()) {
                found = true;
                append(matches.next().captured());
                if (result.rejected)
                    break;
            }
            if (!found)
                issue(t("No supported source was found.", "未找到支持的下载来源。"));
        }
        if (result.rejected)
            break;
    }
    if (result.rejected) {
        result.links.clear();
        result.issues = {t("More than 1000 unique sources; split the batch. Nothing was truncated or added.",
                           "唯一来源超过 1000 个，请拆分批次；未截断或添加任何任务。")};
    }
    return result;
}
} // namespace maskpilot::ui
