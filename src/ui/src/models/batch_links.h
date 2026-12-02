#pragma once
#include <QStringList>

namespace maskpilot::ui {
struct BatchLinks {
    QStringList links, issues;
    qsizetype duplicates = 0;
    bool rejected = false;
};
// Input normalization only; domain and service validation remain authoritative.
QString normalizedDownloadSource(QString text);
BatchLinks parseBatchLinks(const QString& text, bool chinese = false);
} // namespace maskpilot::ui
