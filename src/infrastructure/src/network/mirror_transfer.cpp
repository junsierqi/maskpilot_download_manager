#include <QCryptographicHash>
#include <maskpilot/infrastructure/adapters.h>

namespace maskpilot {
namespace {
class MirrorTransfer final : public ITransferTransport {
  public:
    void run(const Task& task, const std::filesystem::path& work, TransferControl& control,
             const std::function<void(TransferEvent)>& callback) override {
        const auto fail = [&](std::string error) {
            TransferEvent event;
            event.outcome = TransferOutcome::Attention;
            event.error = std::move(error);
            callback(std::move(event));
        };
        if (task.ownerId != "standalone" || !task.projectId.empty() || !task.originGrantId.empty() ||
            task.originAuthenticationRequired || !hasMirrors(task.spec.mirrors)) {
            fail("Verified mirrors require a standalone anonymous file task.");
            return;
        }
        if (const auto error = validateSpec(task.spec); !error.empty()) {
            fail(error);
            return;
        }
        if (std::filesystem::exists(task.spec.destination)) {
            fail("Mirror destination already exists. Existing files were preserved.");
            return;
        }
        // Preserve the adapter's no-network stop gate before probing any mirror.
        if (control.pause || control.cancel ||
            (control.payloadBudget &&
             (control.payloadBudget->failed() || control.payloadBudget->exhausted()))) {
            TransferEvent stopped;
            stopped.outcome = control.cancel ? TransferOutcome::Cancelled : TransferOutcome::Paused;
            callback(std::move(stopped));
            return;
        }
        if (task.spec.connections >= 2 && !task.spec.mirrors.urls.empty() &&
            (task.spec.mirrors.expectedBytes < 0 || task.spec.mirrors.expectedBytes >= 1024 * 1024)) {
            const auto identity =
                QCryptographicHash::hash(QByteArray::fromStdString(task.spec.url + "\n" +
                                                                   task.spec.expectedSha256 + "\n" +
                                                                   encodeMirrors(task.spec.mirrors)),
                                         QCryptographicHash::Sha256)
                    .toHex()
                    .toStdString();
            TransferEvent terminal;
            bool finished = false;
            try {
                makeStripedMirrorTransfer()->run(task, work / "mirrors" / ("striped-" + identity), control,
                                                 [&](TransferEvent event) {
                                                     if (event.outcome == TransferOutcome::Progress)
                                                         callback(std::move(event));
                                                     else {
                                                         terminal = std::move(event);
                                                         finished = true;
                                                     }
                                                 });
            } catch (const std::exception& error) {
                fail(error.what());
                return;
            }
            if (!finished) {
                fail("Parallel mirror transfer did not report a terminal result.");
                return;
            }
            if (!terminal.alternativeSourceAllowed || control.pause || control.cancel ||
                (control.payloadBudget &&
                 (control.payloadBudget->failed() || control.payloadBudget->exhausted()))) {
                callback(std::move(terminal));
                return;
            }
        }
        auto urls = task.spec.mirrors.urls;
        urls.insert(urls.begin(), task.spec.url);
        for (std::size_t index = 0; index < urls.size(); ++index) {
            if (control.pause || control.cancel) {
                TransferEvent stopped;
                stopped.outcome = control.cancel ? TransferOutcome::Cancelled : TransferOutcome::Paused;
                callback(stopped);
                return;
            }
            if (control.payloadBudget &&
                (control.payloadBudget->failed() || control.payloadBudget->exhausted())) {
                TransferEvent stopped;
                stopped.outcome = TransferOutcome::Paused;
                callback(stopped);
                return;
            }
            auto attempt = task;
            attempt.spec.url = urls[index];
            // Retain exact size/SHA policy but do not recursively select alternatives.
            attempt.spec.mirrors.urls.clear();
            TransferEvent terminal;
            bool finished = false;
            const auto cache =
                QCryptographicHash::hash(QByteArray::fromStdString(urls[index]), QCryptographicHash::Sha256)
                    .toHex()
                    .toStdString();
            try {
                makeCurlTransfer()->run(attempt, work / "mirrors" / cache, control, [&](TransferEvent event) {
                    if (event.outcome == TransferOutcome::Progress)
                        callback(std::move(event));
                    else {
                        terminal = std::move(event);
                        finished = true;
                    }
                });
            } catch (const std::exception& error) {
                fail(error.what());
                return;
            }
            if (!finished) {
                fail("The native mirror transfer did not report a terminal result.");
                return;
            }
            if (!terminal.alternativeSourceAllowed || index + 1 == urls.size() || control.pause ||
                control.cancel || terminal.outcome == TransferOutcome::Complete ||
                (control.payloadBudget &&
                 (control.payloadBudget->failed() || control.payloadBudget->exhausted()))) {
                callback(std::move(terminal));
                return;
            }
            TransferEvent next;
            next.phase = TaskState::Probing;
            next.total = task.spec.mirrors.expectedBytes;
            next.error = "Trying reviewed mirror " + std::to_string(index + 2) + " of " +
                         std::to_string(urls.size()) + ".";
            callback(std::move(next));
        }
    }
};
} // namespace
std::unique_ptr<ITransferTransport> makeMirrorTransfer() { return std::make_unique<MirrorTransfer>(); }
} // namespace maskpilot
