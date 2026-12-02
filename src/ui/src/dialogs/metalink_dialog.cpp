#include "metalink_dialog.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include <array>
#include <atomic>
#include <maskpilot/ui/add_download_dialog.h>
#include <thread>

namespace maskpilot::ui {
struct MetalinkDialog::Impl {
    MetalinkInspectionRequest request;
    MetalinkInspectionFunction inspector;
    bool chinese, busy = false, closing = false;
    QLineEdit *source, *root;
    QPushButton *preview, *browse, *destination, *settings;
    QLabel* status;
    struct Result {
        std::atomic_bool done{false};
        std::vector<DownloadSpec> files;
        std::string error;
    };
    std::shared_ptr<Result> result;
    std::jthread worker;
    QString t(const char* en, const char* zh) const { return QString::fromUtf8(chinese ? zh : en); }
    void enable(bool enabled) {
        for (auto* widget : std::array<QWidget*, 6>{source, root, preview, browse, destination, settings})
            widget->setEnabled(enabled);
    }
};
MetalinkDialog::MetalinkDialog(MetalinkInspectionRequest request, MetalinkInspectionFunction inspector,
                               bool chinese, QWidget* parent)
    : QDialog(parent), impl_(std::make_unique<Impl>()) {
    auto& p = *impl_;
    p.request = std::move(request);
    p.inspector = std::move(inspector);
    p.chinese = chinese;
    setObjectName("metalinkDialog");
    setWindowTitle(p.t("Metalink downloads", "Metalink 下载"));
    resize(690, 340);
    auto* layout = new QVBoxLayout(this);
    auto* description = new QLabel(
        p.t("Read a .meta4/.metalink file or HTTP(S) manifest, then review ordinary paused file tasks. "
            "SHA-256 is required. HTTPS mirrors are preferred; source login is never copied to file mirrors. "
            "Up to 1000 files and 4 MiB of XML. No payload is downloaded during preview.",
            "读取 .meta4/.metalink 文件或 HTTP(S) 清单，再审核普通暂停任务。须提供 SHA-256。"
            "优先采用 HTTPS 镜像，不向文件镜像复制来源登录信息。最多 1000 个文件、4 MiB "
            "XML；预览不下载文件内容。"));
    description->setWordWrap(true);
    layout->addWidget(description);
    auto* form = new QFormLayout;
    p.source = new QLineEdit(QString::fromUtf8(p.request.source));
    p.source->setObjectName("metalinkSource");
    p.browse = new QPushButton(p.t("Choose file…", "选择文件…"));
    auto* sourceRow = new QHBoxLayout;
    sourceRow->addWidget(p.source);
    sourceRow->addWidget(p.browse);
    form->addRow(p.t("Manifest file or URL", "清单文件或地址"), sourceRow);
    p.root = new QLineEdit(QString::fromStdU16String(p.request.directory.u16string()));
    p.root->setObjectName("metalinkRoot");
    p.destination = new QPushButton(p.t("Browse…", "浏览…"));
    auto* output = new QHBoxLayout;
    output->addWidget(p.root);
    output->addWidget(p.destination);
    form->addRow(p.t("Save files under", "文件保存目录"), output);
    layout->addLayout(form);
    p.settings = new QPushButton(p.t("Manifest request settings…", "清单请求设置…"));
    layout->addWidget(p.settings, 0, Qt::AlignLeft);
    p.status = new QLabel;
    p.status->setObjectName("metalinkStatus");
    p.status->setTextFormat(Qt::PlainText);
    p.status->setWordWrap(true);
    layout->addWidget(p.status);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Cancel)->setText(p.t("Cancel", "取消"));
    p.preview =
        buttons->addButton(p.t("Read and review files", "读取并审核文件"), QDialogButtonBox::ActionRole);
    p.preview->setObjectName("metalinkPreview");
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, this, &MetalinkDialog::reject);
    connect(p.browse, &QPushButton::clicked, this, [&] {
        const auto selected =
            QFileDialog::getOpenFileName(this, windowTitle(), {}, "Metalink (*.meta4 *.metalink *.xml)");
        if (!selected.isEmpty())
            p.source->setText(selected);
    });
    connect(p.destination, &QPushButton::clicked, this, [&] {
        const auto selected = QFileDialog::getExistingDirectory(this, windowTitle(), p.root->text());
        if (!selected.isEmpty())
            p.root->setText(selected);
    });
    connect(p.settings, &QPushButton::clicked, this, [&] {
        const auto source = p.source->text().trimmed();
        if (!source.startsWith("http://") && !source.startsWith("https://")) {
            p.status->setText(
                p.t("Request settings apply to HTTP(S) manifest URLs.", "请求设置用于 HTTP(S) 清单地址。"));
            return;
        }
        auto spec = p.request.defaults;
        spec.url = source.toStdString();
        spec.destination = std::filesystem::path(p.root->text().toStdU16String()) / "manifest.xml";
        AddDownloadDialog editor(p.chinese, this);
        editor.setSpecification(spec);
        editor.findChild<QCheckBox*>("rememberProxyCredentials")->hide();
        editor.findChild<QComboBox*>("downloadQueue")->setEnabled(false);
        if (editor.exec() == QDialog::Accepted)
            p.request.defaults = editor.specification();
    });
    connect(p.preview, &QPushButton::clicked, this, [&] {
        if (p.busy)
            return;
        auto request = p.request;
        request.source = p.source->text().trimmed().toUtf8().toStdString();
        request.directory = std::filesystem::path(p.root->text().trimmed().toStdU16String());
        if (!p.inspector || request.source.empty() || request.directory.empty()) {
            p.status->setText(p.t("Choose a manifest and output directory.", "请选择清单和输出目录。"));
            return;
        }
        p.result = std::make_shared<Impl::Result>();
        p.busy = true;
        p.enable(false);
        p.status->setText(
            p.t("Reading manifest; no file tasks have been added…", "正在读取清单；尚未添加文件任务…"));
        p.worker = std::jthread(
            [request = std::move(request), inspector = p.inspector, result = p.result](std::stop_token stop) {
                try {
                    result->files = inspector(request, stop);
                } catch (const std::exception& error) {
                    result->error = error.what();
                } catch (...) {
                    result->error = "Metalink inspection failed.";
                }
                result->done.store(true, std::memory_order_release);
            });
    });
    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [&] {
        if (!p.busy || !p.result->done.load(std::memory_order_acquire))
            return;
        p.worker.join();
        p.busy = false;
        if (p.closing) {
            QDialog::reject();
            return;
        }
        if (p.result->error.empty() && !p.result->files.empty()) {
            accept();
            return;
        }
        p.status->setText(p.result->error.empty() ? p.t("The manifest contains no files.", "清单没有文件。")
                                                  : QString::fromUtf8(p.result->error));
        p.enable(true);
    });
    timer->start(30);
}
MetalinkDialog::~MetalinkDialog() = default;
void MetalinkDialog::reject() {
    auto& p = *impl_;
    if (!p.busy) {
        QDialog::reject();
        return;
    }
    p.closing = true;
    p.worker.request_stop();
    p.status->setText(p.t("Stopping inspection…", "正在停止读取…"));
}
std::vector<DownloadSpec> MetalinkDialog::takeFiles() {
    auto& p = *impl_;
    return result() == QDialog::Accepted && !p.busy && p.result ? std::move(p.result->files)
                                                                : std::vector<DownloadSpec>{};
}
} // namespace maskpilot::ui
