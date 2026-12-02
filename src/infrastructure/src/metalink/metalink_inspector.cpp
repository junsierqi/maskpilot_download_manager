#include "metalink_document.h"
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <chrono>
#include <maskpilot/infrastructure/adapters.h>
#include <thread>

namespace maskpilot {
MetalinkInspectionFunction makeMetalinkInspector() {
    return [](const MetalinkInspectionRequest& request, std::stop_token stop) {
        std::string bytes, base;
        if (stop.stop_requested())
            throw std::runtime_error("Metalink inspection cancelled.");
        metalink::validateOutputRoot(request.directory);
        if (request.defaults.kind != TransferKind::Http ||
            request.defaults.httpRequest.method != HttpMethod::Get)
            throw std::invalid_argument("Metalink inspection requires ordinary HTTP GET request settings.");
        if (request.source.starts_with("http://") || request.source.starts_with("https://")) {
            QTemporaryDir temporary;
            if (!temporary.isValid())
                throw std::runtime_error("Cannot create the private Metalink inspection workspace.");
            const auto root =
                std::filesystem::canonical(std::filesystem::path(temporary.path().toStdU16String()));
            Task task;
            task.id = newTaskId();
            task.spec = request.defaults;
            task.spec.kind = TransferKind::Http;
            task.spec.httpRequest = {};
            task.spec.mirrors = {};
            task.spec.expectedSha256.clear();
            task.spec.url = request.source;
            task.spec.destination = root / "manifest.xml";
            task.spec.maxStoredBytes = maxMetalinkBytes;
            task.spec.sameOriginRedirectOnly = true;
            task.spec.connections = 1;
            if (const auto error = validateSpec(task.spec); !error.empty())
                throw std::invalid_argument(error);
            TransferControl control;
            control.speedLimit = task.spec.speedLimit;
            std::stop_callback cancelled(stop, [&] { control.cancel = true; });
            bool timeout = false;
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(60);
            TransferEvent terminal;
            std::jthread timer([&](std::stop_token token) {
                while (!token.stop_requested()) {
                    if (std::chrono::steady_clock::now() >= deadline) {
                        control.cancel = true;
                        return;
                    }
                    std::this_thread::sleep_for(std::chrono::milliseconds(20));
                }
            });
            makeCurlTransfer()->run(task, root / "cache", control, [&](const TransferEvent& event) {
                if (event.outcome != TransferOutcome::Progress)
                    terminal = event;
            });
            timer.request_stop();
            timer.join();
            timeout = std::chrono::steady_clock::now() >= deadline;
            if (stop.stop_requested() || timeout)
                throw std::runtime_error(timeout ? "Metalink inspection exceeded 60 seconds."
                                                 : "Metalink inspection cancelled.");
            if (terminal.outcome != TransferOutcome::Complete)
                throw std::runtime_error("Cannot download the bounded Metalink manifest: " + terminal.error);
            base = terminal.responseUrl.empty() ? request.source : terminal.responseUrl;
            QFile file(QString::fromStdU16String(task.spec.destination.u16string()));
            if (!file.open(QIODevice::ReadOnly))
                throw std::runtime_error("Cannot read the downloaded Metalink manifest.");
            bytes = file.read(maxMetalinkBytes + 1).toStdString();
        } else {
            QFile file(QString::fromUtf8(request.source));
            const QFileInfo info(file);
            if (!info.isFile() || info.isSymLink() || info.size() > static_cast<qint64>(maxMetalinkBytes) ||
                !file.open(QIODevice::ReadOnly))
                throw std::invalid_argument(
                    "Choose a regular local Metalink file up to 4 MiB, or an HTTP(S) URL.");
            bytes = file.read(maxMetalinkBytes + 1).toStdString();
        }
        if (stop.stop_requested())
            throw std::runtime_error("Metalink inspection cancelled.");
        return metalink::parse(bytes, base, request);
    };
}
} // namespace maskpilot
