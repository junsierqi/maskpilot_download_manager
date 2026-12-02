#include "../../src/ui/src/dialogs/ftp_directory_dialog.h"
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <gtest/gtest.h>
#include <maskpilot/infrastructure/adapters.h>
#include <maskpilot/ui/main_window.h>
#include <thread>

using namespace maskpilot;
namespace {
bool waitFor(const std::function<bool()>& condition) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (std::chrono::steady_clock::now() < deadline) {
        QCoreApplication::processEvents();
        if (condition())
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return condition();
}
class FtpDirectoryUi : public ::testing::Test {
    int argc_ = 1;
    char name_[16] = "ftp-ui";
    char* argv_[2] = {name_, nullptr};

  protected:
    QTemporaryDir settingsRoot;
    std::unique_ptr<QApplication> app;
    std::unique_ptr<QTimer> watchdog;
    void SetUp() override {
        if (!qEnvironmentVariableIsSet("MASKPILOT_TEST_NATIVE_UI"))
            qputenv("QT_QPA_PLATFORM", "offscreen");
        app = std::make_unique<QApplication>(argc_, argv_);
        ASSERT_TRUE(settingsRoot.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsRoot.path());
        QSettings settings;
        settings.setValue("language", "en");
        settings.setValue("downloadDirectory", settingsRoot.path());
        settings.setValue("closeToTray", false);
        watchdog = std::make_unique<QTimer>();
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
        QObject::connect(watchdog.get(), &QTimer::timeout, [deadline] {
            if (std::chrono::steady_clock::now() >= deadline)
                if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget()))
                    dialog->reject();
        });
        watchdog->start(100);
    }
    void TearDown() override {
        watchdog.reset();
        app.reset();
    }
};
} // namespace
TEST_F(FtpDirectoryUi, CancellationWaitsForWorkerWithoutAcceptingPartialResult) {
    QTemporaryDir temporary;
    DownloadSpec spec;
    spec.url = "ftp://example.invalid/tree/";
    spec.destination =
        std::filesystem::canonical(std::filesystem::path(temporary.path().toStdU16String())) / "output";
    std::atomic_bool entered{false};
    ui::FtpDirectoryDialog dialog(
        spec,
        [&](const auto& request, std::stop_token stop) {
            entered = true;
            while (!stop.stop_requested())
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            // Even a producer returning a result after cancellation cannot authorize import.
            return std::vector<DownloadSpec>{request};
        },
        false);
    dialog.show();
    dialog.findChild<QPushButton*>("ftpDirectoryPreview")->click();
    ASSERT_TRUE(waitFor([&] { return entered.load(); }));
    dialog.reject();
    ASSERT_TRUE(waitFor([&] { return !dialog.isVisible(); }));
    EXPECT_EQ(dialog.result(), QDialog::Rejected);
    EXPECT_TRUE(dialog.takeFiles().empty());
    EXPECT_FALSE(std::filesystem::exists(spec.destination));
}
TEST_F(FtpDirectoryUi, InvalidInputFailsBeforeInspectorAndEmptyResultStaysOpen) {
    QTemporaryDir temporary;
    DownloadSpec spec;
    spec.url = "https://example.invalid/tree/";
    spec.destination =
        std::filesystem::canonical(std::filesystem::path(temporary.path().toStdU16String())) / "output";
    std::atomic_int calls{0};
    ui::FtpDirectoryDialog dialog(
        spec,
        [&](const auto&, std::stop_token) {
            ++calls;
            return std::vector<DownloadSpec>{};
        },
        false);
    dialog.show();
    auto* preview = dialog.findChild<QPushButton*>("ftpDirectoryPreview");
    preview->click();
    EXPECT_EQ(calls, 0);
    EXPECT_FALSE(dialog.findChild<QLabel*>("ftpDirectoryStatus")->text().isEmpty());
    dialog.findChild<QLineEdit*>("ftpDirectoryUrl")->setText("ftp://example.invalid/tree/");
    preview->click();
    ASSERT_TRUE(waitFor([&] { return calls == 1 && preview->isEnabled(); }));
    EXPECT_TRUE(dialog.isVisible());
    EXPECT_TRUE(dialog.takeFiles().empty());
    dialog.reject();
}
TEST_F(FtpDirectoryUi, ActualMenuReviewKeepsPathsQueueAndDurablePausedReceipts) {
    QTemporaryDir temporary;
    const auto root = std::filesystem::canonical(std::filesystem::path(temporary.path().toStdU16String()));
    auto store = makeSqliteStore(root / "tasks.db");
    DownloadService service(std::move(store.tasks), makeUnifiedTransferFactory(), root / "parts", {},
                            QueueDependencies{std::move(store.queues), makeQueueCivilTime(),
                                              InitialQueueLimits{}, std::move(store.traffic)});
    QueueConfiguration config;
    config.name = "Directory files";
    const auto queue = service.configureQueue(config).get();
    MainWindow window(service);
    std::atomic_int calls{0};
    window.setFtpDirectoryInspector([&](const DownloadSpec& request, std::stop_token) {
        ++calls;
        auto first = request;
        first.url = "ftp://example.invalid/tree/a.bin";
        first.destination /= "a.bin";
        first.startPaused = true;
        first.kind = TransferKind::Ftp;
        auto second = first;
        second.url = "ftp://example.invalid/tree/sub/b.bin";
        second.destination = request.destination / "sub" / "b.bin";
        return std::vector<DownloadSpec>{first, second};
    });
    window.show();
    auto* queues = window.findChild<QComboBox*>("queueFilter");
    ASSERT_NE(queues, nullptr);
    ASSERT_TRUE(waitFor([&] { return queues->findData(QString::fromStdString(queue.id)) >= 0; }));
    queues->setCurrentIndex(queues->findData(QString::fromStdString(queue.id)));
    QTimer automate;
    bool reviewed = false;
    QObject::connect(&automate, &QTimer::timeout, [&] {
        auto* modal = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!modal)
            return;
        if (modal->objectName() == "ftpDirectoryDialog") {
            modal->findChild<QLineEdit*>("ftpDirectoryUrl")->setText("ftp://example.invalid/tree/");
            modal->findChild<QLineEdit*>("ftpDirectoryRoot")
                ->setText(QString::fromStdU16String((root / "output").u16string()));
            auto* preview = modal->findChild<QPushButton*>("ftpDirectoryPreview");
            if (preview->isEnabled()) {
                const auto screenshot = qEnvironmentVariable("MASKPILOT_TEST_FTP_DIRECTORY_SCREENSHOT");
                if (!screenshot.isEmpty())
                    EXPECT_TRUE(modal->grab().save(screenshot));
                preview->click();
            }
        } else if (modal->objectName() == "batchDownloadsDialog") {
            reviewed = true;
            if (service.snapshot().size() == 2) {
                modal->reject();
                automate.stop();
            } else {
                auto* add = modal->findChild<QPushButton*>("batchAdd");
                if (add->isEnabled())
                    add->click();
            }
        }
    });
    automate.start(20);
    QTimer::singleShot(12000, &window, [&] {
        automate.stop();
        if (auto* modal = qobject_cast<QDialog*>(QApplication::activeModalWidget()))
            modal->reject();
    });
    window.findChild<QAction*>("ftpDirectoryAction")->trigger();
    EXPECT_TRUE(reviewed);
    EXPECT_EQ(calls, 1);
    const auto tasks = service.snapshot();
    ASSERT_EQ(tasks.size(), 2);
    for (const auto& task : tasks) {
        EXPECT_EQ(task.queueId, queue.id);
        EXPECT_EQ(task.state, TaskState::Paused);
        EXPECT_EQ(task.runIntent, RunIntent::Paused);
        EXPECT_EQ(task.ownerId, "standalone");
        EXPECT_FALSE(task.requestId.empty());
        EXPECT_EQ(task.spec.destination,
                  task.spec.url.ends_with("/sub/b.bin") ? root / "output/sub/b.bin" : root / "output/a.bin");
    }
    EXPECT_EQ(makeSqliteRepository(root / "tasks.db")->load().size(), 2);
    EXPECT_FALSE(std::filesystem::exists(root / "output"));
}
TEST_F(FtpDirectoryUi, DirectoryActionNeverOverwritesExistingBatchDraft) {
    QTemporaryDir temporary;
    const auto root = std::filesystem::canonical(std::filesystem::path(temporary.path().toStdU16String()));
    DownloadService service(makeSqliteRepository(root / "tasks.db"), makeUnifiedTransferFactory(),
                            root / "parts");
    MainWindow window(service);
    int calls = 0;
    window.setFtpDirectoryInspector([&](const auto&, std::stop_token) {
        ++calls;
        return std::vector<DownloadSpec>{};
    });
    window.show();
    QTimer::singleShot(50, &window, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_NE(dialog, nullptr);
        dialog->findChild<QPlainTextEdit*>("batchInput")->setPlainText("ftp://example.invalid/keep.bin");
        dialog->findChild<QPushButton*>("batchPreview")->click();
        dialog->reject();
    });
    window.findChild<QAction*>("batchDownloadsAction")->trigger();
    QTimer::singleShot(50, &window, [&] {
        auto* message = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
        ASSERT_NE(message, nullptr);
        message->reject();
    });
    window.findChild<QAction*>("ftpDirectoryAction")->trigger();
    EXPECT_EQ(calls, 0);
    EXPECT_TRUE(service.snapshot().empty());
    QTimer::singleShot(50, &window, [&] {
        auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        ASSERT_NE(dialog, nullptr);
        auto* rows = dialog->findChild<QTableWidget*>("batchRows");
        ASSERT_NE(rows, nullptr);
        ASSERT_EQ(rows->rowCount(), 1);
        EXPECT_EQ(rows->item(0, 0)->text(), "ftp://example.invalid/keep.bin");
        dialog->reject();
    });
    window.findChild<QAction*>("batchDownloadsAction")->trigger();
}
