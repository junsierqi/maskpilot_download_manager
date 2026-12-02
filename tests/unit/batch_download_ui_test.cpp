#include "../../src/ui/src/dialogs/batch_download_dialog.h"
#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QFile>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSettings>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <atomic>
#include <gtest/gtest.h>
#include <maskpilot/infrastructure/adapters.h>
#include <maskpilot/ui/main_window.h>
#include <thread>

using namespace maskpilot;
using namespace maskpilot::ui;
namespace {
bool until(const std::function<bool()>& predicate) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    while (std::chrono::steady_clock::now() < end) {
        QCoreApplication::processEvents();
        if (predicate())
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return predicate();
}
template <class T> T* control(QObject& parent, const char* name) {
    auto* result = parent.findChild<T*>(name);
    if (!result)
        throw std::runtime_error(std::string("Missing batch control: ") + name);
    return result;
}
struct Faults {
    std::atomic_int calls{0}, failAt{0};
    std::atomic_int workers{0};
    std::atomic_bool block{false}, entered{false};
};
struct ObservedTransfer final : ITransferTransport {
    std::unique_ptr<ITransferTransport> inner;
    std::shared_ptr<Faults> observed;
    ObservedTransfer(std::unique_ptr<ITransferTransport> value, std::shared_ptr<Faults> f)
        : inner(std::move(value)), observed(std::move(f)) {}
    TransferDescription describe(const DownloadSpec& spec) override { return inner->describe(spec); }
    TorrentMetadata captureMetadata(const DownloadSpec& spec) override {
        return inner->captureMetadata(spec);
    }
    void run(const Task& task, const std::filesystem::path& work, TransferControl& control,
             const std::function<void(TransferEvent)>& callback) override {
        ++observed->workers;
        inner->run(task, work, control, callback);
    }
};
struct Repository final : ITaskRepository {
    std::unique_ptr<ITaskRepository> inner;
    std::shared_ptr<Faults> faults;
    Repository(std::unique_ptr<ITaskRepository> repo, std::shared_ptr<Faults> f)
        : inner(std::move(repo)), faults(std::move(f)) {}
    std::vector<Task> load() override { return inner->load(); }
    void erase(const std::string& id) override { inner->erase(id); }
    void save(const Task& task) override {
        const auto call = ++faults->calls;
        if (faults->block) {
            faults->entered = true;
            const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
            while (faults->block && std::chrono::steady_clock::now() < end)
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        if (call == faults->failAt)
            throw std::runtime_error("Owned injected storage fault");
        inner->save(task);
    }
};
struct Fixture {
    QTemporaryDir temporary;
    std::filesystem::path root;
    std::shared_ptr<Faults> faults = std::make_shared<Faults>();
    std::unique_ptr<DownloadService> service;
    std::shared_ptr<BatchDownloadState> state = std::make_shared<BatchDownloadState>();
    Fixture() {
        if (!temporary.isValid())
            throw std::runtime_error("Cannot create owned batch fixture");
        root = std::filesystem::path(temporary.path().toStdU16String());
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
        QSettings settings;
        settings.setValue("language", "en");
        settings.setValue("downloadDirectory", temporary.path());
        settings.setValue("closeToTray", false);
        open();
        state->queueName = "Default";
    }
    ~Fixture() { faults->block = false; }
    void open() {
        auto store = makeSqliteStore(root / "tasks.db");
        const auto actual = makeUnifiedTransferFactory();
        TransportFactory observed = [actual, stats = faults] {
            return std::make_unique<ObservedTransfer>(actual(), stats);
        };
        service = std::make_unique<DownloadService>(
            std::make_unique<Repository>(std::move(store.tasks), faults), std::move(observed), root / "parts",
            ContextDependencies{std::move(store.contexts), {}},
            QueueDependencies{std::move(store.queues), makeQueueCivilTime(), {}, std::move(store.traffic)});
    }
    DownloadSpec defaults(QString source) {
        DownloadSpec spec;
        spec.url = source.toStdString();
        spec.destination = root / ("item-" + std::to_string(state->rows.size()) + ".bin");
        spec.kind = sourceKind(spec);
        return spec;
    }
    auto dialog() {
        return std::make_unique<BatchDownloadDialog>(
            *service, state, [this](QString source) { return defaults(source); }, false);
    }
    void preview(BatchDownloadDialog& dialog, const QString& text) {
        control<QPlainTextEdit>(dialog, "batchInput")->setPlainText(text);
        control<QPushButton>(dialog, "batchPreview")->click();
    }
};
class BatchDownloadUi : public ::testing::Test {
    int argc_ = 1;
    char name_[16] = "batch-ui";
    char* argv_[2] = {name_, nullptr};

  protected:
    std::unique_ptr<QApplication> app_;
    void SetUp() override {
        if (!qEnvironmentVariableIsSet("MASKPILOT_TEST_NATIVE_UI"))
            qputenv("QT_QPA_PLATFORM", "offscreen");
        app_ = std::make_unique<QApplication>(argc_, argv_);
    }
    void TearDown() override { app_.reset(); }
};
TEST_F(BatchDownloadUi, MixedSourcesAreDurablePausedAndRetainSelectedQueue) {
    Fixture f;
    QueueConfiguration config;
    config.name = "Batch queue";
    f.state->queueId = f.service->configureQueue(config).get().id;
    auto dialog = f.dialog();
    f.preview(*dialog, "https://127.0.0.1:1/a\nftp://127.0.0.1:1/b\n"
                       "magnet:?xt=urn:btih:0123456789012345678901234567890123456789\n"
                       "ed2k://|file|x.bin|3|a448017aaf21d8525fc10ae87aa6729d|/");
    ASSERT_EQ(f.state->rows.size(), 4);
    control<QPushButton>(*dialog, "batchAdd")->click();
    ASSERT_TRUE(until([&] { return !f.state->rows.back().taskId.isEmpty(); }));
    const auto screenshot = qEnvironmentVariable("MASKPILOT_TEST_BATCH_SCREENSHOT");
    if (!screenshot.isEmpty()) {
        dialog->show();
        QCoreApplication::processEvents();
        EXPECT_TRUE(dialog->grab().save(screenshot));
    }
    for (const auto& row : f.state->rows) {
        EXPECT_FALSE(row.taskId.isEmpty());
        EXPECT_TRUE(row.spec.url.empty());
    }
    dialog.reset();
    f.service.reset();
    f.open();
    const auto tasks = f.service->snapshot();
    EXPECT_EQ(f.faults->workers, 0);
    ASSERT_EQ(tasks.size(), 4);
    for (const auto& task : tasks) {
        EXPECT_EQ(task.state, TaskState::Paused);
        EXPECT_EQ(task.runIntent, RunIntent::Paused);
        EXPECT_EQ(task.ownerId, "standalone");
        EXPECT_EQ(task.queueId, f.state->queueId);
        EXPECT_FALSE(task.requestId.empty());
        EXPECT_EQ(task.downloaded, 0);
    }
}
TEST_F(BatchDownloadUi, PartialStorageFailureCanReopenAndRetryWithoutDuplicates) {
    Fixture f;
    f.faults->failAt = 2;
    auto dialog = f.dialog();
    f.preview(*dialog, "https://example.invalid/a\nhttps://example.invalid/b\nhttps://example.invalid/c");
    const auto retryId = f.state->rows[1].requestId;
    control<QPushButton>(*dialog, "batchAdd")->click();
    ASSERT_TRUE(until([&] { return !f.state->rows[1].issue.isEmpty(); }));
    ASSERT_FALSE(f.state->rows[0].taskId.isEmpty());
    EXPECT_TRUE(f.state->rows[2].taskId.isEmpty());
    dialog->reject();
    dialog.reset();
    f.faults->failAt = 0;
    dialog = f.dialog();
    control<QPushButton>(*dialog, "batchAdd")->click();
    ASSERT_TRUE(until([&] { return !f.state->rows[2].taskId.isEmpty(); }));
    EXPECT_EQ(f.state->rows[1].requestId, retryId);
    EXPECT_EQ(f.service->snapshot().size(), 3);
    EXPECT_EQ(f.faults->calls, 4);
    EXPECT_FALSE(control<QPushButton>(*dialog, "batchAdd")->isEnabled());
}
TEST_F(BatchDownloadUi, CloseWaitsForCurrentReceiptAndDoesNotContinueBatch) {
    Fixture f;
    auto dialog = f.dialog();
    f.preview(*dialog, "https://example.invalid/a\nhttps://example.invalid/b");
    f.faults->block = true;
    dialog->show();
    control<QPushButton>(*dialog, "batchAdd")->click();
    ASSERT_TRUE(until([&] { return f.faults->entered.load(); }));
    dialog->close();
    EXPECT_TRUE(dialog->isVisible());
    f.faults->block = false;
    ASSERT_TRUE(until([&] { return !dialog->isVisible(); }));
    EXPECT_FALSE(f.state->rows[0].taskId.isEmpty());
    EXPECT_TRUE(f.state->rows[1].taskId.isEmpty());
    EXPECT_EQ(f.service->snapshot().size(), 1);
}
TEST_F(BatchDownloadUi, SftpUsesExistingEditorAndNeverSavesWithoutTrustedPin) {
    Fixture f;
    auto dialog = f.dialog();
    f.preview(*dialog, "sftp://127.0.0.1:1/owned.bin");
    EXPECT_FALSE(control<QPushButton>(*dialog, "batchAdd")->isEnabled());
    control<QTableWidget>(*dialog, "batchRows")->selectRow(0);
    bool edited = false;
    QTimer driver;
    QObject::connect(&driver, &QTimer::timeout, [&] {
        auto* editor = QApplication::activeModalWidget();
        if (!editor || editor == dialog.get())
            return;
        auto* pin = editor->findChild<QLineEdit*>("sftpHostKey");
        if (!pin) {
            editor->close();
            return;
        }
        driver.stop();
        EXPECT_FALSE(control<QCheckBox>(*editor, "addPaused")->isEnabled());
        pin->setText("SHA256:" + QString(43, 'A'));
        control<QLineEdit>(*editor, "sftpUsername")->setText("owned-user");
        control<QLineEdit>(*editor, "sftpPassword")->setText("owned-transient-password");
        edited = true;
        control<QPushButton>(*editor, "confirmDownload")->click();
    });
    QTimer::singleShot(15000, &driver, [&] {
        driver.stop();
        if (auto* editor = QApplication::activeModalWidget())
            editor->close();
    });
    driver.start(20);
    control<QPushButton>(*dialog, "batchEdit")->click();
    ASSERT_TRUE(edited);
    ASSERT_TRUE(control<QPushButton>(*dialog, "batchAdd")->isEnabled());
    control<QPushButton>(*dialog, "batchAdd")->click();
    ASSERT_TRUE(until([&] { return !f.state->rows[0].taskId.isEmpty(); }));
    EXPECT_TRUE(f.state->rows[0].spec.sftp.password.empty());
    EXPECT_EQ(f.service->snapshot().front().state, TaskState::Paused);
}
TEST_F(BatchDownloadUi, DestinationCollisionRequiresExplicitEdit) {
    Fixture f;
    BatchDownloadDialog dialog(
        *f.service, f.state,
        [&](QString source) {
            auto spec = f.defaults(source);
            spec.destination = f.root / "same.bin";
            return spec;
        },
        false);
    f.preview(dialog, "https://example.invalid/a\nhttps://example.invalid/b");
    EXPECT_FALSE(control<QPushButton>(dialog, "batchAdd")->isEnabled());
    EXPECT_TRUE(f.service->snapshot().empty());
    control<QTableWidget>(dialog, "batchRows")->selectRow(1);
    QTimer::singleShot(30, &dialog, [&] {
        auto* editor = QApplication::activeModalWidget();
        if (!editor) {
            ADD_FAILURE() << "Missing collision request editor";
            return;
        }
        control<QLineEdit>(*editor, "downloadDestination")->setText(f.temporary.filePath("other.bin"));
        control<QPushButton>(*editor, "confirmDownload")->click();
    });
    QTimer::singleShot(15000, &dialog, [] {
        if (auto* editor = qobject_cast<QDialog*>(QApplication::activeModalWidget()))
            editor->reject();
    });
    control<QPushButton>(dialog, "batchEdit")->click();
    ASSERT_TRUE(control<QPushButton>(dialog, "batchAdd")->isEnabled());
    control<QPushButton>(dialog, "batchAdd")->click();
    ASSERT_TRUE(until([&] { return !f.state->rows.back().taskId.isEmpty(); }));
    EXPECT_EQ(f.service->snapshot().size(), 2);
}
TEST_F(BatchDownloadUi, ExistingFileIsPreservedAndReceiptShowsActualReservedDestination) {
    Fixture f;
    QFile original(f.temporary.filePath("item-0.bin"));
    ASSERT_TRUE(original.open(QIODevice::WriteOnly));
    original.write("owned-existing-content");
    original.close();
    auto dialog = f.dialog();
    f.preview(*dialog, "https://example.invalid/a");
    control<QPushButton>(*dialog, "batchAdd")->click();
    ASSERT_TRUE(until([&] { return !f.state->rows[0].taskId.isEmpty(); }));
    EXPECT_TRUE(f.state->rows[0].destination.endsWith("item-0 (1).bin"));
    ASSERT_TRUE(original.open(QIODevice::ReadOnly));
    EXPECT_EQ(original.readAll(), "owned-existing-content");
}
TEST_F(BatchDownloadUi, MainWindowRetainsDraftAcrossActualBatchAction) {
    Fixture f;
    MainWindow window(*f.service);
    auto* action = control<QAction>(window, "batchDownloadsAction");
    bool reopened = false;
    for (int step = 0; step < 2; ++step) {
        QTimer::singleShot(30, &window, [&] {
            auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dialog) {
                ADD_FAILURE() << "Actual batch action did not open a dialog";
                return;
            }
            if (step == 0) {
                control<QPlainTextEdit>(*dialog, "batchInput")->setPlainText("https://example.invalid/a");
                control<QPushButton>(*dialog, "batchPreview")->click();
            } else {
                reopened = control<QTableWidget>(*dialog, "batchRows")->rowCount() == 1;
            }
            dialog->reject();
        });
        QTimer::singleShot(15000, &window, [] {
            if (auto* dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget()))
                dialog->reject();
        });
        action->trigger();
    }
    EXPECT_TRUE(reopened);
    EXPECT_TRUE(f.service->snapshot().empty());
}
} // namespace
