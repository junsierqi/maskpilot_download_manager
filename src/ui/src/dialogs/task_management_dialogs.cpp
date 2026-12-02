#include "batch_download_dialog.h"
#include "../models/task_list_codec.h"
#include "../windows/main_window_p.h"
#include <QHeaderView>
#include <QTreeWidget>
#include <cmath>
namespace maskpilot {
void MainWindow::Impl::details() {
    auto tasks = selected();
    if (tasks.size() != 1)
        return;
    auto task = tasks.front();
    if (task.spec.kind == TransferKind::BitTorrent) {
        torrentDetails(task);
        return;
    }
    auto* dialog = new QDialog(window);
    dialog->setObjectName("taskDetailsDialog");
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->resize(640, 420);
    dialog->setWindowTitle(t("Download details", "任务详情"));
    auto* layout = new QVBoxLayout(dialog);
    auto* text = new QPlainTextEdit;
    text->setObjectName("taskDetailsText");
    text->setReadOnly(true);
    layout->addWidget(text);
    auto update = [this, text, id = task.id] {
        auto list = service.snapshot();
        auto it = std::find_if(list.begin(), list.end(), [&](const auto& value) { return value.id == id; });
        if (it == list.end())
            return;
        auto safe = QUrl(qs(it->spec.url));
        safe.setQuery(QString());
        safe.setFragment({});
        // File-link separators are not a normal URL authority; preserve the ED2K display explicitly.
        auto displayedSource =
            it->spec.kind == TransferKind::Ed2k ? qs(it->spec.url) : safe.toDisplayString();
        QString ed2kDetails;
        QString mirrorDetails;
        if (hasMirrors(it->spec.mirrors)) {
            auto actual = QUrl(qs(it->responseUrl));
            actual.setQuery(QString{});
            actual.setFragment({});
            actual.setUserInfo({});
            mirrorDetails =
                "\n" + t("Reviewed sources: ", "已审核来源：") +
                QString::number(it->spec.mirrors.urls.size() + 1) +
                "\nSHA-256: " + qs(it->spec.expectedSha256) + "\n" + t("Expected bytes: ", "预期字节数：") +
                (it->spec.mirrors.expectedBytes >= 0 ? QString::number(it->spec.mirrors.expectedBytes)
                                                     : t("Unknown", "未知")) +
                "\n" + t("Actual response: ", "实际响应：") + actual.toDisplayString() + "\n";
        }
        if (it->spec.kind == TransferKind::Ed2k) {
            try {
                const auto link = parseEd2kFileLink(it->spec.url);
                ed2kDetails = "\nED2K MD4: " + qs(link.hash) + "\n" +
                              t("Connected sources: ", "已连接来源：") + QString::number(it->peers) + "\n" +
                              t("Configured servers: ", "已配置服务器：") +
                              QString::number(it->spec.ed2k.servers.size()) + "\n" +
                              t("Direct sources: ", "直接来源：") +
                              QString::number(it->spec.ed2k.sources.size() + link.sources.size()) + "\n";
                ed2kDetails += t("Kad bootstrap nodes: ", "Kad 引导节点：") +
                               QString::number(it->spec.ed2k.kadNodes.size()) + "\n";
                if (!link.aichRoot.empty())
                    ed2kDetails += "AICH: " + qs(link.aichRoot) + "\n";
            } catch (const std::invalid_argument&) {
                ed2kDetails = t("\nInvalid saved ED2K link\n", "\n已保存的 ED2K 链接无效\n");
            }
        }
        text->setPlainText(t("File: ", "文件：") + pathString(it->spec.destination) + "\n\n" +
                           t("Source: ", "来源：") + displayedSource + "\n" + t("Status: ", "状态：") +
                           stateText(it->state, chinese) + "\n" + t("Request: ", "请求：") +
                           (it->spec.kind == TransferKind::Ed2k ? t("ED2K verified parts", "ED2K 分块校验")
                            : it->spec.httpRequest.method == HttpMethod::Post
                                ? t("POST; body is never saved; each submission requires confirmation",
                                    "POST；请求体从不保存，每次提交需要确认")
                                : QStringLiteral("GET")) +
                           "\n" + t("Transferred: ", "已下载：") + bytes(it->downloaded) + " / " +
                           bytes(it->total) + "\n" + t("Connections: ", "连接数：") +
                           QString::number(it->spec.connections) + "\n" +
                           t("Resume identity: ", "续传身份验证：") +
                           (it->resumable ? t("Validated", "已验证") : t("Not available", "不可用")) + "\n" +
                           t("Retries: ", "重试次数：") + QString::number(it->retries) + "\n" +
                           t("Completion scan: ", "完成后扫描：") + scanText(*it, chinese) + ed2kDetails +
                           mirrorDetails + "\n\n" + qs(it->error));
    };
    update();
    auto* tick = new QTimer(dialog);
    QObject::connect(tick, &QTimer::timeout, dialog, update);
    tick->start(1000);
    auto* close = new QDialogButtonBox(QDialogButtonBox::Close);
    QObject::connect(close, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    layout->addWidget(close);
    dialog->show();
}

struct MainWindow::Impl::ImportBatch {
    std::vector<DownloadSpec> specs;
    std::vector<std::string> requestIds;
    std::size_t next = 0, contextBound = 0;
    int version = 0;
    bool busy = false;
};
namespace {
enum class ImportReview { Cancel, Confirm, Discard };
ImportReview reviewImport(QWidget* parent, const std::vector<DownloadSpec>& specs, std::size_t completed,
                          int version, std::size_t contextBound, bool chinese, bool retained = false) {
    const auto t = [chinese](const char* en, const char* zh) { return QString::fromUtf8(chinese ? zh : en); };
    QDialog dialog(parent);
    dialog.setObjectName("taskImportPreview");
    dialog.setWindowTitle(t("Review standalone import", "检查独立任务导入"));
    dialog.resize(960, 520);
    auto* layout = new QVBoxLayout(&dialog);
    auto* summary = new QLabel(&dialog);
    summary->setObjectName("taskImportSummary");
    summary->setWordWrap(true);
    auto message = t("%1 tasks; %2 already imported; %3 remaining. Imported tasks belong to "
                     "standalone/default queue and remain "
                     "paused. "
                     "Context bindings and credentials are not restored.",
                     "%1 个任务；已导入 %2 个；剩余 %3 "
                     "个。导入任务属于独立下载区／默认队列并保持暂停；不会恢复环境绑定和凭据。")
                       .arg(specs.size())
                       .arg(completed)
                       .arg(specs.size() - completed);
    if (contextBound)
        message += "\n" + t("%1 context-bound sources will be imported as standalone.",
                            "%1 个上下文来源将导入为独立任务。")
                              .arg(contextBound);
    if (version == 1)
        message +=
            "\n" +
            t("Version 1 did not record source-login requirements. Review login needs before resuming.",
              "版本 1 未记录来源登录要求。恢复前请检查登录需求。");
    if (retained)
        message += "\n" + t("Cancel keeps the remaining requests for later. Discard remaining leaves "
                            "imported tasks untouched.",
                            "取消会保留剩余请求。丢弃剩余请求不会更改已导入的任务。");
    summary->setText(message);
    layout->addWidget(summary);
    auto* tree = new QTreeWidget(&dialog);
    tree->setObjectName("taskImportPreviewTasks");
    tree->setHeaderLabels({t("Source", "来源"), t("Destination", "目标"), t("Proxy route", "代理路径"),
                           t("Source login", "来源登录"), t("Proxy login", "代理登录"),
                           t("Request", "请求")});
    for (std::size_t n = completed; n < specs.size(); ++n) {
        const auto& spec = specs[n];
        const auto sourceAuth = requiresOriginAuthentication(spec)
                                    ? t("Required; reenter credentials", "需要；请重新输入凭据")
                                : version == 1 ? t("Unknown (version 1)", "未知（版本 1）")
                                               : t("Not required", "不需要");
        new QTreeWidgetItem(tree, {qs(spec.url), pathString(spec.destination),
                                   spec.proxy.empty() ? t("Direct", "直连") : qs(spec.proxy), sourceAuth,
                                   spec.proxyAuthenticationRequired
                                       ? t("Required; reenter credentials", "需要；请重新输入凭据")
                                       : t("Not required", "不需要"),
                                   spec.httpRequest.method == HttpMethod::Post
                                       ? t("POST; reenter body and confirm", "POST；重新输入请求体并确认")
                                       : QStringLiteral("GET")});
    }
    tree->setRootIsDecorated(false);
    tree->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    tree->header()->setStretchLastSection(true);
    layout->addWidget(tree);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel, &dialog);
    auto* confirm = buttons->addButton(retained ? t("Retry remaining into standalone", "重试剩余独立任务")
                                                : t("Import into standalone", "导入为独立任务"),
                                       QDialogButtonBox::AcceptRole);
    confirm->setObjectName("confirmTaskImport");
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (retained) {
        auto* discard =
            buttons->addButton(t("Discard remaining", "丢弃剩余请求"), QDialogButtonBox::DestructiveRole);
        discard->setObjectName("discardTaskImport");
        QObject::connect(discard, &QPushButton::clicked, &dialog, [&dialog] { dialog.done(2); });
    }
    layout->addWidget(buttons);
    const auto result = dialog.exec();
    return result == 2                   ? ImportReview::Discard
           : result == QDialog::Accepted ? ImportReview::Confirm
                                         : ImportReview::Cancel;
}
} // namespace
void MainWindow::Impl::exportTasks() {
    const auto path = QFileDialog::getSaveFileName(window,
                                                   t("Export task list — contains URLs and torrent metadata",
                                                     "导出任务列表（包含原始地址与种子元数据）"),
                                                   "downloads.json", "JSON (*.json)");
    if (path.isEmpty())
        return;
    try {
        const auto output = ui::encodeTaskList(all);
        QSaveFile file(path);
        if (!file.open(QIODevice::WriteOnly) || file.write(output) != output.size() || !file.commit())
            throw std::runtime_error("Cannot save the exported task list.");
    } catch (const std::exception& error) {
        QMessageBox::warning(window, t("Export failed", "导出失败"), qs(error.what()));
    }
}
void MainWindow::Impl::importTasks() {
    if (pendingImport) {
        if (pendingImport->busy) {
            notify("MaskPilot", t("An import is still being saved.", "导入仍在保存。"));
            return;
        }
        const auto decision =
            reviewImport(window, pendingImport->specs, pendingImport->next, pendingImport->version,
                         pendingImport->contextBound, chinese, true);
        if (decision == ImportReview::Confirm)
            continueImport();
        else if (decision == ImportReview::Discard)
            pendingImport.reset();
        return;
    }
    const auto path =
        QFileDialog::getOpenFileName(window, t("Import task list", "导入任务列表"), {}, "JSON (*.json)");
    if (path.isEmpty())
        return;
    try {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly) || file.size() > 32 * 1024 * 1024)
            throw std::runtime_error("Cannot read this task list (maximum 32 MiB).");
        auto decoded = ui::decodeTaskList(file.readAll(),
                                          [this](const QString& url) { return window->defaultSpec(url); });
        auto batch = std::make_shared<ImportBatch>();
        batch->version = decoded.version;
        batch->contextBound = decoded.contextBoundCount;
        auto future = std::make_shared<std::future<std::vector<DownloadSpec>>>(
            service.prepareImport(std::move(decoded.downloads)));
        batch->busy = true;
        pendingImport = batch;
        auto* poll = new QTimer(window);
        QObject::connect(poll, &QTimer::timeout, window, [this, poll, future, batch] {
            if (future->wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                return;
            poll->stop();
            poll->deleteLater();
            try {
                batch->specs = future->get();
                if (pendingImport != batch)
                    throw std::runtime_error("Another import is already pending.");
                batch->busy = false;
                if (reviewImport(window, batch->specs, 0, batch->version, batch->contextBound, chinese) !=
                    ImportReview::Confirm) {
                    pendingImport.reset();
                    return;
                }
                for (std::size_t n = 0; n < batch->specs.size(); ++n)
                    batch->requestIds.push_back(newTaskId());
                pendingImport = batch;
                continueImport();
            } catch (const std::exception& error) {
                if (pendingImport == batch)
                    pendingImport.reset();
                QMessageBox::warning(window, t("Import failed", "导入失败"), qs(error.what()));
            }
        });
        poll->start(50);
    } catch (const std::exception& error) {
        QMessageBox::warning(window, t("Import failed", "导入失败"), qs(error.what()));
    }
}
void MainWindow::Impl::continueImport() {
    const auto batch = pendingImport;
    if (!batch || batch->busy)
        return;
    if (batch->next == batch->specs.size()) {
        const auto count = batch->next;
        pendingImport.reset();
        contextFilter->setCurrentIndex(contextFilter->findData("standalone"));
        queueFilter->setCurrentIndex(queueFilter->findData(defaultQueueId));
        notify("MaskPilot",
               t("Imported %1 paused standalone tasks.", "已导入 %1 个暂停的独立任务。").arg(count));
        return;
    }
    batch->busy = true;
    auto result = std::make_shared<std::future<std::string>>(
        service.add(batch->specs[batch->next], batch->requestIds[batch->next], false));
    auto* poll = new QTimer(window);
    QObject::connect(poll, &QTimer::timeout, window, [this, poll, batch, result] {
        if (result->wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return;
        poll->stop();
        poll->deleteLater();
        batch->busy = false;
        try {
            result->get();
            ++batch->next;
            continueImport();
        } catch (const std::exception&) {
            QMessageBox::warning(
                window, t("Import paused", "导入已暂停"),
                t("%1 tasks were imported; %2 remain. Existing tasks were preserved. "
                  "Choose Import tasks again to review and retry only the remaining tasks.",
                  "已导入 %1 个任务；剩余 %2 个。现有任务已保留。再次选择导入任务可检查并仅重试剩余任务。")
                    .arg(batch->next)
                    .arg(batch->specs.size() - batch->next));
        }
    });
    poll->start(50);
}

void MainWindow::Impl::batch(QString input) {
    window->cancelCompletionCountdown();
    if (!pendingBatch) {
        pendingBatch = std::make_shared<ui::BatchDownloadState>();
        pendingBatch->queueId = selectedQueueId();
        const auto queue = std::find_if(knownQueues.begin(), knownQueues.end(),
                                       [&](const auto& value) { return value.id == pendingBatch->queueId; });
        pendingBatch->queueName = queue != knownQueues.end() ? qs(queue->name) : t("Default", "默认队列");
    }
    if (!input.isEmpty()) {
        if (pendingBatch->rows.empty()) {
            if (!pendingBatch->input.isEmpty())
                pendingBatch->input += '\n';
            pendingBatch->input += input;
        } else {
            QMessageBox::information(window, t("Batch already open", "已有批次"),
                                     t("The new links were not imported. Finish or discard the existing "
                                       "draft, then paste or drop them again. Saved tasks are preserved.",
                                       "新链接尚未导入。请先完成或丢弃现有草稿，再次粘贴或拖放链接；"
                                       "已保存的任务将保留。"));
        }
    }
    ui::BatchDownloadDialog dialog(service, pendingBatch,
                                   [this](QString source) { return window->defaultSpec(source); }, chinese,
                                   window, mediaInspector);
    dialog.exec();
    if (std::any_of(pendingBatch->rows.begin(), pendingBatch->rows.end(),
                    [](const auto& row) { return !row.taskId.isEmpty(); })) {
        contextFilter->setCurrentIndex(contextFilter->findData("standalone"));
        queueFilter->setCurrentIndex(queueFilter->findData(qs(pendingBatch->queueId)));
    }
    if (pendingBatch->rows.empty() && pendingBatch->input.trimmed().isEmpty())
        pendingBatch.reset();
}
} // namespace maskpilot
