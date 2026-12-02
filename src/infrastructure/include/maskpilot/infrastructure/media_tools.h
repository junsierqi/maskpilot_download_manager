#pragma once
#include <QStringList>
#include <maskpilot/application/media.h>
#include <maskpilot/infrastructure/adapters.h>

namespace maskpilot {
QStringList mediaArguments(const Task& task, const std::filesystem::path& workDirectory,
                           std::int64_t speedLimit);
using MediaOutputProbeFunction = std::function<MediaOutputInfo(
    const DownloadSpec&, const std::filesystem::path&, const std::filesystem::path&, TransferControl&)>;
// Composition/test seam; ordinary transports always use the owned local output probe.
std::unique_ptr<ITransferTransport> makeMediaTransfer(MediaOutputProbeFunction probe = {});
std::shared_ptr<IMediaInspector> makeMediaInspector();
} // namespace maskpilot
