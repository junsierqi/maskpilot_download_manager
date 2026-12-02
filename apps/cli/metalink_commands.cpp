#include "metalink_commands.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <chrono>
#include <iostream>
#include <maskpilot/infrastructure/adapters.h>
#include <set>
#include <thread>

int runMetalinkCommand(maskpilot::DownloadService& service, const maskpilot::DownloadSpec& defaults,
                       bool inspectOnly) {
    using namespace maskpilot;
    const MetalinkInspectionRequest request{defaults.url, defaults.destination, defaults};
    const auto files = makeMetalinkInspector()(request, {});
    if (inspectOnly) {
        QJsonArray array;
        for (const auto& spec : files) {
            QJsonArray mirrors;
            for (const auto& url : spec.mirrors.urls)
                mirrors.append(QString::fromStdString(url));
            array.append(QJsonObject{{"url", QString::fromStdString(spec.url)},
                                     {"destination", QString::fromStdU16String(spec.destination.u16string())},
                                     {"sha256", QString::fromStdString(spec.expectedSha256)},
                                     {"bytes", static_cast<double>(spec.mirrors.expectedBytes)},
                                     {"mirrors", mirrors}});
        }
        std::cout << QJsonDocument(QJsonObject{{"files", array}}).toJson(QJsonDocument::Compact).constData()
                  << '\n';
        return 0;
    }
    std::set<std::string> ids;
    for (auto spec : files) {
        spec.startPaused = true;
        const auto id = service.add(spec).get();
        ids.insert(id);
        std::cout << "TASK_ID " << id << std::endl;
    }
    if (defaults.startPaused)
        return 0;
    for (const auto& id : ids)
        service.resume(id);
    const auto pauseRunning = [&] {
        for (const auto& task : service.snapshot())
            if (ids.contains(task.id) && !isTerminal(task.state) && task.state != TaskState::NeedsAttention &&
                task.state != TaskState::PolicyWaiting && task.state != TaskState::Paused)
                service.pause(task.id);
    };
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(180);
    while (std::chrono::steady_clock::now() < deadline) {
        if (const auto error = service.lastError(); !error.empty()) {
            pauseRunning();
            std::cerr << error << '\n';
            return 1;
        }
        std::size_t complete = 0;
        for (const auto& task : service.snapshot()) {
            if (!ids.contains(task.id))
                continue;
            if (task.state == TaskState::Completed)
                ++complete;
            else if (task.state == TaskState::NeedsAttention || task.state == TaskState::Failed ||
                     task.state == TaskState::PolicyWaiting) {
                pauseRunning();
                std::cerr << task.error << '\n';
                return task.state == TaskState::PolicyWaiting ? 4 : 1;
            }
        }
        if (complete == ids.size()) {
            std::cout << "Completed " << complete << " verified Metalink files\n";
            return 0;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    pauseRunning();
    std::cerr << "Metalink verification deadline reached; unfinished tasks were paused.\n";
    return 3;
}
