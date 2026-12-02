#include "ftp_directory_dialog.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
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
struct FtpDirectoryDialog::Impl {
    DownloadSpec spec;
    FtpDirectoryInspectionFunction inspector;
    bool chinese, busy = false, closing = false;
    QLineEdit *source, *root;
    QLabel* status;
    QPushButton *preview, *settings, *browse;
    struct Result {
        std::atomic_bool done{false};
        std::vector<DownloadSpec> files;
        std::string error;
    };
    std::shared_ptr<Result> result;
    std::jthread worker;
    QString t(const char* en, const char* zh) const { return QString::fromUtf8(chinese ? zh : en); }
    DownloadSpec request() const {
        auto value = spec;
        value.url = source->text().trimmed().toUtf8().toStdString();
        value.destination = std::filesystem::path(root->text().trimmed().toStdU16String());
        value.startPaused = true;
        validateFtpDirectoryRequest(value);
        return value;
    }
};
FtpDirectoryDialog::FtpDirectoryDialog(DownloadSpec spec, FtpDirectoryInspectionFunction inspector,
                                       bool chinese, QWidget* parent)
    : QDialog(parent), impl_(std::make_unique<Impl>()) {
    auto& p = *impl_;
    p.spec = std::move(spec);
    p.inspector = std::move(inspector);
    p.chinese = chinese;
    setObjectName("ftpDirectoryDialog");
    setWindowTitle(p.t("FTP directory downloads", "FTP 目录下载"));
    resize(650, 300);
    auto* layout = new QVBoxLayout(this);
    auto* description =
        new QLabel(p.t("List a directory before adding paused file tasks. Relative paths are preserved. "
                       "Up to 1000 files, depth 8; MLSD is required. Empty directories are not copied.",
                       "先列出目录，再添加暂停的文件任务，保留相对路径。最多 1000 个文件、8 层子目录；"
                       "服务器须支持 MLSD。不复制空目录。"));
    description->setWordWrap(true);
    layout->addWidget(description);
    auto* form = new QFormLayout;
    p.source = new QLineEdit(QString::fromStdString(p.spec.url));
    p.source->setObjectName("ftpDirectoryUrl");
    p.root = new QLineEdit(QString::fromStdU16String(p.spec.destination.u16string()));
    p.root->setObjectName("ftpDirectoryRoot");
    form->addRow(p.t("Source directory", "来源目录"), p.source);
    auto* destination = new QHBoxLayout;
    destination->addWidget(p.root);
    p.browse = new QPushButton(p.t("Browse…", "浏览…"));
    destination->addWidget(p.browse);
    form->addRow(p.t("Save tree under", "目录保存到"), destination);
    layout->addLayout(form);
    p.settings = new QPushButton(p.t("Login, TLS and proxy settings…", "登录、TLS 和代理设置…"));
    p.settings->setObjectName("ftpDirectorySettings");
    layout->addWidget(p.settings, 0, Qt::AlignLeft);
    p.status = new QLabel;
    p.status->setTextFormat(Qt::PlainText);
    p.status->setWordWrap(true);
    p.status->setObjectName("ftpDirectoryStatus");
    layout->addWidget(p.status);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    p.preview =
        buttons->addButton(p.t("List and review files", "列出并检查文件"), QDialogButtonBox::ActionRole);
    p.preview->setObjectName("ftpDirectoryPreview");
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::rejected, this, &FtpDirectoryDialog::reject);
    connect(p.browse, &QPushButton::clicked, this, [&] {
        const auto selected = QFileDialog::getExistingDirectory(this, windowTitle(), p.root->text());
        if (!selected.isEmpty())
            p.root->setText(selected);
    });
    connect(p.settings, &QPushButton::clicked, this, [&] {
        auto request = p.spec;
        request.url = p.source->text().trimmed().toUtf8().toStdString();
        request.destination = std::filesystem::path(p.root->text().trimmed().toStdU16String());
        request.startPaused = true;
        AddDownloadDialog editor(p.chinese, this);
        editor.setWindowTitle(p.t("Directory request settings", "目录请求设置"));
        editor.setSpecification(request);
        // Persistence decisions belong to each reviewed child task, never to enumeration.
        editor.findChild<QCheckBox*>("rememberProxyCredentials")->hide();
        editor.findChild<QComboBox*>("downloadQueue")->setEnabled(false);
        if (editor.exec() == QDialog::Accepted) {
            p.spec = editor.specification();
            p.spec.startPaused = true;
            p.source->setText(QString::fromStdString(p.spec.url));
            p.root->setText(QString::fromStdU16String(p.spec.destination.u16string()));
        }
    });
    connect(p.preview, &QPushButton::clicked, this, [&] {
        try {
            auto request = p.request();
            if (!p.inspector)
                throw std::runtime_error("FTP directory discovery is unavailable.");
            p.result = std::make_shared<Impl::Result>();
            p.busy = true;
            for (auto* control : std::array<QWidget*, 5>{p.source, p.root, p.settings, p.preview, p.browse})
                control->setEnabled(false);
            p.status->setText(
                p.t("Listing directory; no tasks have been added…", "正在列出目录；尚未添加任何任务…"));
            p.worker = std::jthread([request = std::move(request), inspector = p.inspector,
                                     result = p.result](std::stop_token stop) {
                try {
                    result->files = inspector(request, stop);
                } catch (const std::exception& error) {
                    result->error = error.what();
                } catch (...) {
                    result->error = "FTP directory discovery failed.";
                }
                result->done.store(true, std::memory_order_release);
            });
        } catch (const std::exception& error) {
            p.busy = false;
            for (auto* control : std::array<QWidget*, 5>{p.source, p.root, p.settings, p.preview, p.browse})
                control->setEnabled(true);
            p.status->setText(QString::fromUtf8(error.what()));
        }
    });
    auto* poll = new QTimer(this);
    connect(poll, &QTimer::timeout, this, [&] {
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
        p.status->setText(p.result->error.empty()
                              ? p.t("No files found. No tasks were added.", "未找到文件，未添加任务。")
                              : QString::fromUtf8(p.result->error.c_str()));
        for (auto* control : std::array<QWidget*, 5>{p.source, p.root, p.settings, p.preview, p.browse})
            control->setEnabled(true);
    });
    poll->start(30);
}
FtpDirectoryDialog::~FtpDirectoryDialog() = default;
std::vector<DownloadSpec> FtpDirectoryDialog::takeFiles() {
    impl_->spec = {};
    if (result() != QDialog::Accepted || impl_->busy || !impl_->result || !impl_->result->error.empty()) {
        if (impl_->result && !impl_->busy)
            impl_->result->files.clear();
        return {};
    }
    return std::move(impl_->result->files);
}
void FtpDirectoryDialog::reject() {
    if (impl_->busy) {
        impl_->closing = true;
        impl_->worker.request_stop();
        impl_->status->setText(impl_->t("Cancelling directory discovery…", "正在取消目录枚举…"));
    } else
        QDialog::reject();
}
} // namespace maskpilot::ui
