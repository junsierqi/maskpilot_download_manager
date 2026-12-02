#include "batch_download_dialog.h"
#include "../models/batch_links.h"
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <maskpilot/ui/add_download_dialog.h>

namespace maskpilot::ui {
QString BatchDownloadDialog::t(const char* en, const char* zh) const {
    return QString::fromUtf8(chinese_ ? zh : en);
}
BatchDownloadDialog::BatchDownloadDialog(DownloadService& service, std::shared_ptr<BatchDownloadState> state,
                                         std::function<DownloadSpec(QString)> defaults, bool chinese,
                                         QWidget* parent, MediaInspectionFunction inspector)
    : QDialog(parent), service_(service), state_(std::move(state)), defaults_(std::move(defaults)),
      chinese_(chinese), inspector_(std::move(inspector)) {
    setObjectName("batchDownloadsDialog");
    setWindowTitle(t("Batch standalone downloads", "批量独立下载"));
    resize(780, 620);
    auto* layout = new QVBoxLayout(this);
    auto* label = new QLabel(t("Add paused tasks to %1. Paste links or one numeric template per line "
                               "(file{001..010}.zip). Preview and edit request settings before adding.",
                               "添加为暂停任务至 %1。粘贴链接或每行一个数字模板（file{001..010}.zip），"
                               "预览并编辑请求设置后添加。")
                                 .arg(state_->queueName));
    label->setTextFormat(Qt::PlainText);
    label->setWordWrap(true);
    layout->addWidget(label);
    input_ = new QPlainTextEdit(state_->input);
    input_->setObjectName("batchInput");
    layout->addWidget(input_);
    auto* actions = new QHBoxLayout;
    preview_ = new QPushButton(t("Extract && preview", "提取并预览"));
    preview_->setObjectName("batchPreview");
    edit_ = new QPushButton(t("Edit selected request…", "编辑选中请求…"));
    edit_->setObjectName("batchEdit");
    clear_ = new QPushButton(t("Start new batch…", "开始新批次…"));
    clear_->setObjectName("batchClear");
    actions->addWidget(preview_);
    actions->addWidget(edit_);
    actions->addStretch();
    actions->addWidget(clear_);
    layout->addLayout(actions);
    table_ = new QTableWidget(0, 3);
    table_->setObjectName("batchRows");
    table_->setHorizontalHeaderLabels(
        {t("Source", "来源"), t("Destination", "保存位置"), t("Result", "结果")});
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setWordWrap(false);
    table_->setTextElideMode(Qt::ElideMiddle);
    layout->addWidget(table_, 2);
    message_ = new QLabel;
    message_->setObjectName("batchMessage");
    message_->setTextFormat(Qt::PlainText);
    message_->setWordWrap(true);
    layout->addWidget(message_);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    add_ = buttons->addButton(t("Add ready paused", "添加已就绪项为暂停任务"), QDialogButtonBox::ActionRole);
    add_->setObjectName("batchAdd");
    layout->addWidget(buttons);
    timer_ = new QTimer(this);
    timer_->setInterval(30);
    connect(timer_, &QTimer::timeout, this, [this] { receipt(); });
    connect(buttons, &QDialogButtonBox::rejected, this, &BatchDownloadDialog::reject);
    connect(preview_, &QPushButton::clicked, this, [this] { preview(); });
    connect(edit_, &QPushButton::clicked, this, [this] { edit(); });
    connect(table_, &QTableWidget::itemSelectionChanged, this, [this] { refresh(); });
    connect(table_, &QTableWidget::cellDoubleClicked, this, [this] { edit(); });
    connect(input_, &QPlainTextEdit::textChanged, this, [this] { state_->input = input_->toPlainText(); });
    connect(clear_, &QPushButton::clicked, this, [this] {
        if (QMessageBox::question(this, t("Start new batch", "开始新批次"),
                                  t("Discard this draft and its receipts? Saved tasks will remain.",
                                    "丢弃本批草稿和回执？已保存的任务将保留。")) != QMessageBox::Yes)
            return;
        state_->rows.clear();
        input_->clear();
        message_->clear();
        refresh();
    });
    connect(add_, &QPushButton::clicked, this, [this] {
        running_ = true;
        next();
    });
    refresh();
}
void BatchDownloadDialog::preview() {
    if (!state_->rows.empty())
        return;
    const auto parsed = parseBatchLinks(input_->toPlainText(), chinese_);
    for (const auto& source : parsed.links) {
        BatchDownloadRow row;
        row.source = source;
        row.spec = defaults_(source);
        row.spec.startPaused = true;
        row.destination = QString::fromStdU16String(row.spec.destination.u16string());
        state_->rows.push_back(std::move(row));
    }
    auto diagnostics = parsed.issues.mid(0, 3).join('\n');
    if (parsed.issues.size() > 3)
        diagnostics +=
            "\n" + t("Additional input errors exist; correct or split the input and preview again.",
                     "还存在其他输入错误；请修正或拆分输入后重新预览。");
    message_->setText(t("%1 sources; %2 duplicates skipped.", "%1 个来源；已跳过 %2 个重复项。")
                          .arg(parsed.links.size())
                          .arg(parsed.duplicates) +
                      (diagnostics.isEmpty() ? QString{} : "\n" + diagnostics));
    refresh();
}
void BatchDownloadDialog::edit() {
    const auto selected = table_->currentRow();
    if (running_ || selected < 0 || selected >= static_cast<int>(state_->rows.size()))
        return;
    auto& row = state_->rows[selected];
    if (row.attempted || !row.taskId.isEmpty())
        return;
    AddDownloadDialog editor(chinese_, this);
    editor.setSpecification(row.spec);
    editor.setMediaInspector(inspector_);
    DownloadQueue queue;
    queue.id = state_->queueId;
    queue.name = state_->queueName.toStdString();
    editor.setQueues({queue}, state_->queueId, false);
    if (auto* paused = editor.findChild<QCheckBox*>("addPaused")) {
        paused->setChecked(true);
        paused->setEnabled(false);
    }
    if (editor.exec() != QDialog::Accepted)
        return;
    row.spec = editor.specification();
    row.spec.startPaused = true;
    row.source = QString::fromStdString(row.spec.url);
    row.destination = QString::fromStdU16String(row.spec.destination.u16string());
    row.rememberProxy = editor.rememberProxyCredentials();
    refresh();
}
void BatchDownloadDialog::refresh() {
    // Selection changes during table rebuilding must not recursively rebuild it.
    const QSignalBlocker blocked(table_);
    const auto selected = table_->currentRow();
    table_->setRowCount(static_cast<int>(state_->rows.size()));
    const auto destinationKey = [](const QString& value) {
        auto key = QDir::cleanPath(QFileInfo(value).absoluteFilePath());
#ifdef _WIN32
        key = key.toCaseFolded();
#endif
        return key;
    };
    QHash<QString, int> destinations;
    for (const auto& row : state_->rows)
        ++destinations[destinationKey(row.destination)];
    bool ready = false;
    for (int i = 0; i < table_->rowCount(); ++i) {
        auto& row = state_->rows[i];
        row.ready = false;
        QString status;
        if (!row.taskId.isEmpty()) {
            status = row.savedStatus;
        } else {
            auto problem = QString::fromStdString(validateSpec(row.spec));
            if (destinations.value(destinationKey(row.destination)) > 1)
                problem = t("Duplicate destination; edit the file name.", "保存位置重复，请编辑文件名。");
            status = !problem.isEmpty() ? problem : !row.issue.isEmpty() ? row.issue : t("Ready", "已就绪");
            row.ready = problem.isEmpty();
            ready = ready || row.ready;
        }
        table_->setItem(i, 0, new QTableWidgetItem(row.source));
        table_->setItem(i, 1, new QTableWidgetItem(row.destination));
        table_->setItem(i, 2, new QTableWidgetItem(status));
        table_->item(i, 0)->setToolTip(row.source);
        table_->item(i, 1)->setToolTip(row.destination);
        table_->item(i, 2)->setToolTip(status);
    }
    if (selected >= 0 && selected < table_->rowCount())
        table_->selectRow(selected);
    input_->setReadOnly(!state_->rows.empty() || running_);
    preview_->setEnabled(state_->rows.empty() && !running_);
    clear_->setEnabled(!running_);
    edit_->setEnabled(!running_ && selected >= 0 && selected < table_->rowCount() &&
                      !state_->rows[selected].attempted);
    add_->setEnabled(!running_ && ready);
}
void BatchDownloadDialog::next() {
    refresh();
    if (closing_) {
        running_ = false;
        QDialog::reject();
        return;
    }
    for (std::size_t i = 0; i < state_->rows.size(); ++i) {
        auto& row = state_->rows[i];
        // The same readiness displayed in the preview governs submission.
        if (!row.ready)
            continue;
        active_ = i;
        row.attempted = true;
        row.issue.clear();
        row.spec.startPaused = true;
        pending_.emplace(service_.add(row.spec, row.requestId, row.rememberProxy, state_->queueId));
        timer_->start();
        refresh();
        return;
    }
    running_ = false;
    message_->setText(t("Batch stopped. Saved tasks remain paused; review any remaining rows.",
                        "批次已停止。已保存任务保持暂停，请检查剩余项目。"));
    refresh();
}
void BatchDownloadDialog::receipt() {
    if (!pending_ || pending_->wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        return;
    timer_->stop();
    auto& row = state_->rows[active_];
    try {
        row.taskId = QString::fromStdString(pending_->get());
        row.savedStatus = t("Saved; paused intent", "已保存；保持暂停意图");
        for (const auto& task : service_.snapshot())
            if (QString::fromStdString(task.id) == row.taskId) {
                row.destination = QString::fromStdU16String(task.spec.destination.u16string());
                row.savedStatus = task.state == TaskState::Paused
                                      ? t("Saved paused", "已保存为暂停任务")
                                      : t("Saved; review task status", "已保存；请检查任务状态");
                break;
            }
        row.spec = {}; // Drop the draft's transient credentials after durable acknowledgement.
    } catch (const std::exception&) {
        row.issue = t("Save failed. Check source metadata, task storage and queue availability, then retry. "
                      "Saved rows are skipped. Start a new batch to change attempted requests.",
                      "保存失败。请检查来源元数据、任务存储和队列状态后重试；已保存项目会被跳过。"
                      "如需修改已尝试的请求，请开始新批次。");
        running_ = false;
        message_->setText(row.issue);
    }
    pending_.reset();
    if (closing_ || running_)
        next();
    else
        refresh();
}
void BatchDownloadDialog::reject() {
    state_->input = input_->toPlainText();
    if (pending_) {
        closing_ = true;
        message_->setText(t("Waiting for the current save receipt; no further tasks will be added.",
                            "正在等待当前保存回执，不会继续添加其他任务。"));
        return;
    }
    QDialog::reject();
}
} // namespace maskpilot::ui
