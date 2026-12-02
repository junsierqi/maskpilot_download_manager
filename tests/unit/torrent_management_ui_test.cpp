#include "../../src/ui/src/models/task_list_codec.h"
#include "../../src/ui/src/style/appearance.h"
#include <QApplication>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QPlainTextEdit>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSpinBox>
#include <QTabWidget>
#include <QTemporaryDir>
#include <gtest/gtest.h>
#include <maskpilot/application/download_service.h>
#include <maskpilot/infrastructure/adapters.h>
#include <maskpilot/ui/add_download_dialog.h>

using namespace maskpilot;
TEST(TorrentManagementUi, ActualEditorStrictTaskListAndPausedServiceStorePreservePolicy) {
    if (!qEnvironmentVariableIsSet("MASKPILOT_TEST_NATIVE_UI"))
        qputenv("QT_QPA_PLATFORM", "offscreen");
    int argc = 1;
    char name[] = "TorrentManagementUi";
    char* argv[]{name, nullptr};
    QApplication app(argc, argv);
    QTemporaryDir temporary;
    QCoreApplication::setOrganizationName("MaskPilotTests");
    QCoreApplication::setApplicationName("TorrentManagementUi");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
    DownloadSpec spec;
    spec.url = "magnet:?xt=urn:btih:aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa";
    const auto root = std::filesystem::path(temporary.path().toStdU16String());
    spec.destination = root / "payload";
    spec.startPaused = true;
    spec.kind = TransferKind::BitTorrent;
    spec.torrent.trackers = {"https://tracker.example/announce"};
    spec.torrent.trackerSubscriptions = {"https://lists.example/trackers.txt"};
    spec.torrent.replaceTrackers = true;
    spec.torrent.trackerRefreshMinutes = 30;
    spec.torrent.seedAfterDownload = true;
    spec.torrent.seedRatioPermille = 1250;
    spec.torrent.seedSeconds = 120;
    const auto check = [&](const DownloadSpec& value) {
        EXPECT_EQ(value.torrent.trackers, spec.torrent.trackers);
        EXPECT_EQ(value.torrent.trackerSubscriptions, spec.torrent.trackerSubscriptions);
        EXPECT_TRUE(value.torrent.replaceTrackers);
        EXPECT_EQ(value.torrent.trackerRefreshMinutes, 30);
        EXPECT_EQ(value.torrent.seedRatioPermille, 1250);
        EXPECT_EQ(value.torrent.seedSeconds, 120);
        EXPECT_TRUE(value.torrent.seedAfterDownload);
    };
    for (const bool chinese : {false, true}) {
        AddDownloadDialog dialog(chinese);
        dialog.setStyleSheet(ui::styleSheet());
        dialog.setSpecification(spec);
        check(dialog.specification());
        auto* tabs = dialog.findChild<QTabWidget*>();
        ASSERT_NE(tabs, nullptr);
        int index = -1;
        for (int n = 0; n < tabs->count(); ++n)
            if (tabs->tabText(n) == "BT / Magnet")
                index = n;
        ASSERT_GE(index, 0);
        tabs->setCurrentIndex(index);
        dialog.show();
        QApplication::processEvents();
        if (const auto screenshot = qEnvironmentVariable("MASKPILOT_BT_UI_SCREENSHOT");
            !screenshot.isEmpty()) {
            const auto prefix = screenshot + (chinese ? ".zh" : ".en");
            EXPECT_TRUE(dialog.grab().save(prefix + ".png"));
            dialog.resize(560, 610);
            auto* scroll = qobject_cast<QScrollArea*>(tabs->widget(index));
            ASSERT_NE(scroll, nullptr);
            scroll->verticalScrollBar()->setValue(scroll->verticalScrollBar()->maximum());
            QApplication::processEvents();
            EXPECT_TRUE(dialog.grab().save(prefix + ".narrow.png"));
        }
        Task task;
        task.spec = dialog.specification();
        auto encoded = ui::encodeTaskList({task});
        const auto decoded = ui::decodeTaskList(encoded, [](const QString&) { return DownloadSpec{}; });
        ASSERT_EQ(decoded.downloads.size(), 1U);
        check(decoded.downloads.front());
        auto legacy = encoded;
        legacy.replace("\"version\":2", "\"version\":1");
        EXPECT_THROW(ui::decodeTaskList(legacy, [](const QString&) { return DownloadSpec{}; }),
                     std::invalid_argument);
        encoded.replace("\"seedSeconds\":120", "\"seedSeconds\":-1");
        EXPECT_THROW(ui::decodeTaskList(encoded, [](const QString&) { return DownloadSpec{}; }),
                     std::invalid_argument);
        dialog.findChild<QPlainTextEdit*>("torrentSubscriptions")->setPlainText("file:///private");
        EXPECT_THROW(dialog.specification(), std::invalid_argument);
    }
    const auto database = root / "tasks.db";
    std::string id;
    {
        DownloadService service(makeSqliteRepository(database), makeUnifiedTransferFactory(), root / "work");
        id = service.add(spec).get();
        const auto tasks = service.snapshot();
        ASSERT_EQ(tasks.size(), 1U);
        EXPECT_EQ(tasks.front().state, TaskState::Paused);
        check(tasks.front().spec);
        EXPECT_FALSE(std::filesystem::exists(spec.destination));
    }
    const auto persisted = makeSqliteRepository(database)->load();
    ASSERT_EQ(persisted.size(), 1U);
    EXPECT_EQ(persisted.front().id, id);
    check(persisted.front().spec);
}
