#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QLineEdit>
#include <QSettings>
#include <QTabWidget>
#include <QTemporaryDir>
#include <gtest/gtest.h>
#include <maskpilot/ui/add_download_dialog.h>

using namespace maskpilot;
TEST(DashLiveUi, BothLanguagesRetainDashOptionsAndSwitchDestinationSuffixWithoutLosingLimits) {
    if (!qEnvironmentVariableIsSet("MASKPILOT_TEST_NATIVE_UI"))
        qputenv("QT_QPA_PLATFORM", "offscreen");
    int argc = 1;
    char name[] = "dash-ui";
    char* argv[]{name, nullptr};
    QApplication app(argc, argv);
    QTemporaryDir settingsRoot;
    ASSERT_TRUE(settingsRoot.isValid());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsRoot.path());
    for (const bool chinese : {false, true}) {
        AddDownloadDialog dialog(chinese);
        DownloadSpec spec;
        spec.url = "https://source.test/live.mpd";
        spec.destination = std::filesystem::path(settingsRoot.path().toStdU16String()) / "record.mp4";
        spec.kind = TransferKind::Live;
        spec.live = {LiveFormat::Dash, 17, 2097153};
        dialog.setSpecification(spec);
        auto* live = dialog.findChild<QCheckBox*>("liveRecording");
        auto* format = dialog.findChild<QComboBox*>("liveFormat");
        ASSERT_NE(live, nullptr);
        ASSERT_NE(format, nullptr);
        EXPECT_TRUE(live->isChecked());
        EXPECT_EQ(format->currentIndex(), 2);
        EXPECT_EQ(dialog.specification().live, spec.live);
        format->setCurrentIndex(0);
        EXPECT_EQ(dialog.specification().destination.extension(), ".ts");
        format->setCurrentIndex(1);
        EXPECT_EQ(dialog.specification().destination.extension(), ".flv");
        format->setCurrentIndex(2);
        EXPECT_EQ(dialog.specification().destination.extension(), ".mp4");
        EXPECT_EQ(dialog.specification().live.durationSeconds, 17);
        EXPECT_EQ(dialog.specification().live.maxBytes, 2097153);
        auto* tabs = dialog.findChild<QTabWidget*>("downloadOptionsTabs");
        ASSERT_NE(tabs, nullptr);
        for (int index = 0; index < tabs->count(); ++index)
            if (tabs->widget(index)->isAncestorOf(format))
                tabs->setCurrentIndex(index);
        dialog.resize(720, 650);
        dialog.show();
        QCoreApplication::processEvents();
        if (const auto prefix = qEnvironmentVariable("MASKPILOT_DASH_UI_SCREENSHOT"); !prefix.isEmpty())
            EXPECT_TRUE(dialog.grab().save(prefix + (chinese ? "-zh.png" : "-en.png")));
    }
}
