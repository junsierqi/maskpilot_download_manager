#pragma once
#include <QByteArray>
#include <maskpilot/application/ports.h>

namespace maskpilot::media_process {
void validateOutputProbe(const DownloadSpec&);
MediaOutputInfo parseOutput(const QByteArray&);
MediaOutputInfo inspectOutput(const DownloadSpec&, const std::filesystem::path&, const std::filesystem::path&,
                              TransferControl&);
} // namespace maskpilot::media_process
