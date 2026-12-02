#include "../../src/ui/src/dialogs/metalink_dialog.h"
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QTabWidget>
#include <QTableView>
#include <QTemporaryDir>
#include <QTimer>
#include <gtest/gtest.h>
#include <maskpilot/infrastructure/adapters.h>
#include <maskpilot/ui/add_download_dialog.h>
#include <maskpilot/ui/main_window.h>
#include <thread>

using namespace maskpilot;
namespace {
bool metalinkWait(const std::function<bool()>& predicate) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (std::chrono::steady_clock::now() < deadline) {
        QCoreApplication::processEvents();
        if (predicate())
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return predicate();
}
class MetalinkUi : public ::testing::Test {
    int argc = 1;
    char name[16] = "metalink-ui";
    char* argv[2] = {name, nullptr};

  protected:
    std::unique_ptr<QApplication> app;
    QTemporaryDir settingsRoot;
    void SetUp() override {
        if (!qEnvironmentVariableIsSet("MASKPILOT_TEST_NATIVE_UI"))
            qputenv("QT_QPA_PLATFORM", "offscreen");
        app = std::make_unique<QApplication>(argc, argv);
        ASSERT_TRUE(settingsRoot.isValid());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsRoot.path());
        QSettings settings;
        settings.setValue("language", "en");
        settings.setValue("downloadDirectory", settingsRoot.path());
        settings.setValue("closeToTray", false);
    }
    void TearDown() override { app.reset(); }
};
} // namespace
TEST_F(MetalinkUi, RequestEditorRetainsMirrorsAndExplainsBothLanguages) {
    for (const bool chinese : {false, true}) {
        AddDownloadDialog dialog(chinese);
        DownloadSpec spec;
        spec.url = "https://primary.test/a";
        spec.destination = "a.bin";
        spec.expectedSha256 = std::string(64, 'c');
        spec.mirrors = {{"https://mirror.test/a"}, 123};
        dialog.setSpecification(spec);
        EXPECT_EQ(dialog.specification().mirrors, spec.mirrors);
        auto* urls = dialog.findChild<QPlainTextEdit*>("mirrorUrls");
        ASSERT_NE(urls, nullptr);
        urls->setPlainText("https://other.test/b");
        EXPECT_EQ(dialog.specification().mirrors.urls, std::vector<std::string>{"https://other.test/b"});
        auto* tabs = dialog.findChild<QTabWidget*>();
        ASSERT_NE(tabs, nullptr);
        for (int index = 0; index < tabs->count(); ++index)
            if (tabs->widget(index)->isAncestorOf(urls))
                tabs->setCurrentIndex(index);
        dialog.resize(720, 650);
        dialog.show();
        QCoreApplication::processEvents();
        if (const auto prefix = qEnvironmentVariable("MASKPILOT_METALINK_UI_SCREENSHOT"); !prefix.isEmpty())
            EXPECT_TRUE(dialog.grab().save(prefix + (chinese ? "-editor-zh.png" : "-editor-en.png")));
    }
}
TEST_F(MetalinkUi, SuccessfulInspectionReturnsPausedReviewWithoutAddingTasks) {
    QTemporaryDir temporary;
    ASSERT_TRUE(temporary.isValid());
    MetalinkInspectionRequest request;
    request.source = "https://manifest.test/a.meta4";
    request.directory =
        std::filesystem::canonical(std::filesystem::path(temporary.path().toStdU16String())) / "output";
    for (const bool chinese : {false, true}) {
        ui::MetalinkDialog dialog(
            request,
            [](const auto& input, std::stop_token) {
                DownloadSpec spec;
                spec.url = "https://source.test/a";
                spec.destination = input.directory / "a.bin";
                spec.expectedSha256 = std::string(64, 'a');
                spec.startPaused = true;
                return std::vector<DownloadSpec>{spec};
            },
            chinese);
        dialog.show();
        QCoreApplication::processEvents();
        if (const auto prefix = qEnvironmentVariable("MASKPILOT_METALINK_UI_SCREENSHOT"); !prefix.isEmpty())
            EXPECT_TRUE(dialog.grab().save(prefix + (chinese ? "-manifest-zh.png" : "-manifest-en.png")));
        dialog.resize(540, 340);
        QCoreApplication::processEvents();
        if (const auto prefix = qEnvironmentVariable("MASKPILOT_METALINK_UI_SCREENSHOT"); !prefix.isEmpty())
            EXPECT_TRUE(dialog.grab().save(prefix + (chinese ? "-narrow-zh.png" : "-narrow-en.png")));
        dialog.findChild<QPushButton*>("metalinkPreview")->click();
        ASSERT_TRUE(metalinkWait([&] { return dialog.result() == QDialog::Accepted; }));
        const auto files = dialog.takeFiles();
        ASSERT_EQ(files.size(), 1u);
        EXPECT_TRUE(files[0].startPaused);
        EXPECT_FALSE(std::filesystem::exists(request.directory));
    }
}
TEST_F(MetalinkUi, CancellationDiscardsLateResultsAndErrorsStayInDialog) {
    MetalinkInspectionRequest request;
    request.source = "https://manifest.test/a.meta4";
    request.directory = "output";
    std::atomic_bool entered{false};
    ui::MetalinkDialog dialog(
        request,
        [&](const auto&, std::stop_token stop) {
            entered = true;
            while (!stop.stop_requested())
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            return std::vector<DownloadSpec>{DownloadSpec{}};
        },
        false);
    dialog.show();
    dialog.findChild<QPushButton*>("metalinkPreview")->click();
    ASSERT_TRUE(metalinkWait([&] { return entered.load(); }));
    dialog.reject();
    ASSERT_TRUE(metalinkWait([&] { return !dialog.isVisible(); }));
    EXPECT_TRUE(dialog.takeFiles().empty());
    ui::MetalinkDialog invalid(
        request,
        [](const auto&, std::stop_token) -> std::vector<DownloadSpec> {
            throw std::invalid_argument("Owned manifest error");
        },
        false);
    invalid.show();
    auto* preview = invalid.findChild<QPushButton*>("metalinkPreview");
    preview->click();
    ASSERT_TRUE(metalinkWait([&] { return preview->isEnabled(); }));
    EXPECT_TRUE(invalid.isVisible());
    EXPECT_EQ(invalid.findChild<QLabel*>("metalinkStatus")->text(), "Owned manifest error");
    EXPECT_TRUE(invalid.takeFiles().empty());
}
TEST_F(MetalinkUi, ActualMenuSharesReviewedQueueAndDurablePausedReceipts) {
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
    window.setMetalinkInspector([&](const MetalinkInspectionRequest& request, std::stop_token) {
        ++calls;
        auto first = request.defaults;
        first.url = "https://example.invalid/tree/a.bin";
        first.destination = request.directory / "a.bin";
        first.expectedSha256 = std::string(64, 'a');
        first.mirrors = {{"https://mirror.test/a"}, 42};
        first.startPaused = true;
        first.kind = TransferKind::Http;
        auto second = first;
        second.url = "https://example.invalid/tree/sub/b.bin";
        second.destination = request.directory / "sub" / "b.bin";
        return std::vector<DownloadSpec>{first, second};
    });
    window.show();
    auto* queues = window.findChild<QComboBox*>("queueFilter");
    ASSERT_NE(queues, nullptr);
    ASSERT_TRUE(metalinkWait([&] { return queues->findData(QString::fromStdString(queue.id)) >= 0; }));
    queues->setCurrentIndex(queues->findData(QString::fromStdString(queue.id)));
    QTimer automate;
    bool reviewed = false;
    QObject::connect(&automate, &QTimer::timeout, [&] {
        auto* modal = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if (!modal)
            return;
        if (modal->objectName() == "metalinkDialog") {
            modal->findChild<QLineEdit*>("metalinkSource")->setText("https://example.invalid/tree/");
            modal->findChild<QLineEdit*>("metalinkRoot")
                ->setText(QString::fromStdU16String((root / "output").u16string()));
            auto* preview = modal->findChild<QPushButton*>("metalinkPreview");
            if (preview->isEnabled()) {
                const auto screenshot = qEnvironmentVariable("MASKPILOT_TEST_METALINK_SCREENSHOT");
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
    window.findChild<QAction*>("metalinkAction")->trigger();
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
    auto* table = window.findChild<QTableView*>();
    ASSERT_NE(table, nullptr);
    ASSERT_TRUE(metalinkWait([&] { return table->model()->rowCount() == 2; }));
    table->selectRow(0);
    auto* detailsAction = window.findChild<QAction*>("taskDetailsAction");
    ASSERT_TRUE(metalinkWait([&] { return detailsAction->isEnabled(); }));
    detailsAction->trigger();
    auto* details = window.findChild<QDialog*>("taskDetailsDialog");
    ASSERT_NE(details, nullptr);
    const auto text = details->findChild<QPlainTextEdit*>("taskDetailsText")->toPlainText();
    EXPECT_TRUE(text.contains("Reviewed sources: 2"));
    EXPECT_TRUE(text.contains(QString(64, 'a')));
    EXPECT_TRUE(text.contains("Expected bytes: 42"));
    details->close();
}
