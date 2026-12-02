#pragma once
#include <QStringList>

namespace maskpilot::ui {
inline constexpr qsizetype maxBatchInputBytes = 4 * 1024 * 1024;
inline constexpr qsizetype maxBatchInputLines = 10000;
struct BatchLinks {
    QStringList links, issues;
    qsizetype duplicates = 0;
    bool rejected = false;
};
// Input normalization only; domain and service validation remain authoritative.
QString normalizedDownloadSource(QString text);
BatchLinks parseBatchLinks(const QString& text, bool chinese = false);
} // namespace maskpilot::ui
