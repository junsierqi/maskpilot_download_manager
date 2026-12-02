#include "../../src/infrastructure/src/media/rtmp_protocol.h"
#include "../../src/ui/src/models/task_list_codec.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QSettings>
#include <QTabWidget>
#include <QTemporaryDir>
#include <gtest/gtest.h>
#include <maskpilot/ui/add_download_dialog.h>
using namespace maskpilot;
namespace {
rtmp::Reader reader(const QByteArray& bytes, qsizetype& at, std::size_t& credited) {
    return [&, bytes](std::size_t n, bool media) {
        if (n > static_cast<std::size_t>(bytes.size() - at))
            throw std::runtime_error("Owned wire ended.");
        auto b = bytes.mid(at, n);
        at += n;
        if (media)
            credited += n;
        return b;
    };
}
} // namespace
TEST(Rtmp, ChunkCompressionInterleavingExtendedTimestampsAndCreditsRetainExactBodies) {
    const rtmp::Message a{0x1000000, 7, 9, QByteArray(301, 'v')}, b{900, 7, 8, QByteArray(25, 'a')};
    auto first = rtmp::encode(a, 5);
    auto second = rtmp::encode(b, 6);
    const auto wire = first.left(16 + 128) + second + first.mid(16 + 128);
    rtmp::Decoder decoder;
    qsizetype at = 0;
    std::size_t credited = 0;
    const auto read = reader(wire, at, credited);
    const auto audio = decoder.next(read);
    EXPECT_EQ(audio.body, b.body);
    EXPECT_EQ(audio.timestamp, b.timestamp);
    const auto video = decoder.next(read);
    EXPECT_EQ(video.body, a.body);
    EXPECT_EQ(video.timestamp, a.timestamp);
    EXPECT_EQ(video.stream, 7u);
    EXPECT_EQ(credited, 326u);
    EXPECT_EQ(at, wire.size());
    // fmt1 delta/length/type, fmt2 delta, then fmt3 starts a new message with the inherited delta.
    auto compressed = rtmp::encode({100, 2, 8, "one"}, 4);
    compressed += char(0x44) + rtmp::integer(20, 3) + rtmp::integer(3, 3) + char(8) + "two";
    compressed += static_cast<char>(0x84u) + rtmp::integer(30, 3) + "tri";
    compressed += static_cast<char>(0xc4u) + QByteArray("for");
    rtmp::Decoder c;
    at = 0;
    credited = 0;
    const auto cr = reader(compressed, at, credited);
    for (auto time : {100u, 120u, 150u, 180u})
        EXPECT_EQ(c.next(cr).timestamp, time);
}
TEST(Rtmp, MalformedWireAndAmfCannotExceedDeclaredBounds) {
    for (const auto& wire : {QByteArray::fromHex("c4"), QByteArray::fromHex("04000000ffffff09"),
                             QByteArray::fromHex("040000000000000900000000")}) {
        rtmp::Decoder d;
        qsizetype at = 0;
        std::size_t credited = 0;
        EXPECT_THROW(d.next(reader(wire, at, credited)), std::exception);
    }
    rtmp::Decoder d;
    EXPECT_THROW(d.chunkSize(0), std::exception);
    EXPECT_THROW(d.chunkSize(1048577), std::exception);
    const QVariantMap map{{"code", "NetConnection.Connect.Success"},
                          {"nested", QVariantMap{{"objectEncoding", 0.0}}},
                          {"enabled", true}};
    const auto values =
        rtmp::command(rtmp::amf("_result") + rtmp::amf(1.0) + rtmp::amf(QVariant{}) + rtmp::amf(map));
    ASSERT_EQ(values.size(), 4);
    EXPECT_EQ(values[3].toMap(), map);
    for (auto malformed :
         {QByteArray::fromHex("02000461"), QByteArray::fromHex("0cffffffff"), QByteArray::fromHex("0102"),
          QByteArray::fromHex("007ff0000000000000"), QByteArray(300000, 'x')})
        EXPECT_THROW(rtmp::command(malformed), std::exception);
    QByteArray nested;
    for (int n = 0; n < 18; ++n)
        nested += QByteArray::fromHex("0a00000001");
    nested += char(5);
    EXPECT_THROW(rtmp::command(nested), std::exception);
}
TEST(Rtmp, DomainAndTaskListKeepClassicFlvAndRejectWrongModesOrHttpAuthority) {
    Task task;
    task.id = "owned-rtmp";
    auto& s = task.spec;
    s.url = "rtmps://source.test/app/live?token=owned";
    s.destination = std::filesystem::temp_directory_path() / "record.flv";
    s.kind = TransferKind::Live;
    s.live = {LiveFormat::Flv, 17, 2097153};
    EXPECT_TRUE(validateSpec(s).empty()) << validateSpec(s);
    const auto decoded =
        ui::decodeTaskList(ui::encodeTaskList({task}), [](const auto&) { return DownloadSpec{}; });
    ASSERT_EQ(decoded.downloads.size(), 1);
    EXPECT_EQ(decoded.downloads[0].url, s.url);
    EXPECT_EQ(decoded.downloads[0].live, s.live);
    s.cookie = "private";
    EXPECT_FALSE(validateSpec(s).empty());
    s.cookie.clear();
    s.live.format = LiveFormat::Dash;
    EXPECT_FALSE(validateSpec(s).empty());
    s.live.format = LiveFormat::Flv;
    s.kind = TransferKind::Http;
    EXPECT_FALSE(validateSpec(s).empty());
}
TEST(RtmpUi, BothLanguagesRetainRtmpAndExistingFlvOptionsWithoutChangingLimits) {
    if (!qEnvironmentVariableIsSet("MASKPILOT_TEST_NATIVE_UI"))
        qputenv("QT_QPA_PLATFORM", "offscreen");
    int argc = 1;
    char name[] = "rtmp-ui";
    char* argv[]{name, nullptr};
    QApplication app(argc, argv);
    QTemporaryDir root;
    ASSERT_TRUE(root.isValid());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, root.path());
    for (bool chinese : {false, true}) {
        AddDownloadDialog dialog(chinese);
        DownloadSpec spec;
        spec.url = "rtmp://source.test/app/live";
        spec.destination = std::filesystem::path(root.path().toStdU16String()) / "record.flv";
        spec.kind = TransferKind::Live;
        spec.live = {LiveFormat::Flv, 17, 2097153};
        dialog.setSpecification(spec);
        auto* format = dialog.findChild<QComboBox*>("liveFormat");
        ASSERT_NE(format, nullptr);
        EXPECT_EQ(format->currentIndex(), 3);
        EXPECT_EQ(dialog.specification().live, spec.live);
        EXPECT_EQ(dialog.specification().url, spec.url);
        format->setCurrentIndex(2);
        EXPECT_EQ(dialog.specification().destination.extension(), ".mp4");
        format->setCurrentIndex(3);
        EXPECT_EQ(dialog.specification().destination.extension(), ".flv");
        EXPECT_EQ(dialog.specification().live, spec.live);
        auto* tabs = dialog.findChild<QTabWidget*>("downloadOptionsTabs");
        ASSERT_NE(tabs, nullptr);
        for (int i = 0; i < tabs->count(); ++i)
            if (tabs->widget(i)->isAncestorOf(format))
                tabs->setCurrentIndex(i);
        dialog.resize(720, 650);
        dialog.show();
        QCoreApplication::processEvents();
        if (const auto prefix = qEnvironmentVariable("MASKPILOT_RTMP_UI_SCREENSHOT"); !prefix.isEmpty())
            EXPECT_TRUE(dialog.grab().save(prefix + (chinese ? "-zh.png" : "-en.png")));
    }
}

#ifdef MASKPILOT_DASH_TEST_MUXER
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <fstream>
#include <maskpilot/application/download_service.h>
#include <maskpilot/infrastructure/adapters.h>
#include <thread>
namespace {
bool rtmpPump(const std::function<bool()>& condition) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (std::chrono::steady_clock::now() < end) {
        QCoreApplication::processEvents();
        if (condition())
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return condition();
}
struct RtmpFeed {
    QProcess process;
    QUrl url;
    explicit RtmpFeed(const std::filesystem::path& counter) {
        const auto script =
            std::filesystem::path(__FILE__).parent_path().parent_path() / "integration/rtmp_test.py";
        process.start(MASKPILOT_DASH_TEST_PYTHON, {QString::fromStdU16String(script.u16string()), "--serve",
                                                   "--muxer", MASKPILOT_DASH_TEST_MUXER, "--counter",
                                                   QString::fromStdU16String(counter.u16string())});
        if (!process.waitForStarted(10000))
            throw std::runtime_error("Cannot start owned RTMP native fixture.");
        for (int tick = 0; tick < 200 && !process.canReadLine(); ++tick)
            process.waitForReadyRead(100);
        url = QUrl(QJsonDocument::fromJson(process.readLine()).object()["url"].toString());
        if (!url.isValid() || url.isEmpty())
            throw std::runtime_error("Missing owned RTMP endpoint: " +
                                     process.readAllStandardError().toStdString());
    }
    ~RtmpFeed() {
        process.closeWriteChannel();
        if (!process.waitForFinished(3000)) {
            process.kill();
            process.waitForFinished(3000);
        }
    }
};
} // namespace
TEST(RtmpNative, PauseResumeFinishCancelAndPublicationRaceUseExistingTaskService) {
    int argc = 1;
    char name[] = "rtmp-native";
    char* argv[]{name, nullptr};
    QCoreApplication app(argc, argv);
    QTemporaryDir tmp;
    ASSERT_TRUE(tmp.isValid());
    const auto root = std::filesystem::canonical(std::filesystem::path(tmp.path().toStdU16String()));
    const auto counter = root / "counter.txt";
    RtmpFeed feed(counter);
    const auto count = [&] {
        int n = 0;
        std::ifstream(counter) >> n;
        return n;
    };
    DownloadService service(makeSqliteRepository(root / "tasks.db"), makeUnifiedTransferFactory(),
                            root / "parts");
    DownloadSpec spec;
    spec.url = feed.url.toEncoded().toStdString();
    spec.destination = root / "record.flv";
    spec.kind = TransferKind::Live;
    spec.live = {LiveFormat::Flv, 20, 2097153};
    const auto state = [&](const std::string& id) {
        for (const auto& task : service.snapshot())
            if (task.id == id)
                return task;
        return Task{};
    };
    const auto id = service.add(spec).get();
    ASSERT_TRUE(rtmpPump(
        [&] { return state(id).downloaded > 1000 || state(id).state == TaskState::NeedsAttention; }));
    ASSERT_GT(state(id).downloaded, 1000) << state(id).error;
    service.pause(id);
    ASSERT_TRUE(rtmpPump([&] { return state(id).state == TaskState::Paused; }));
    EXPECT_FALSE(std::filesystem::exists(spec.destination));
    const auto before = count();
    service.resume(id);
    ASSERT_TRUE(rtmpPump([&] { return count() > before && state(id).downloaded > 1000; }));
    service.finishRecording(id);
    ASSERT_TRUE(rtmpPump([&] {
        return state(id).state == TaskState::Completed || state(id).state == TaskState::NeedsAttention;
    }));
    ASSERT_EQ(state(id).state, TaskState::Completed) << state(id).error;
    QProcess decode;
    decode.start(MASKPILOT_DASH_TEST_MUXER,
                 {"-v", "error", "-err_detect", "explode", "-i",
                  QString::fromStdU16String(spec.destination.u16string()), "-f", "null", "-"});
    ASSERT_TRUE(decode.waitForStarted(10000));
    ASSERT_TRUE(decode.waitForFinished(15000));
    EXPECT_EQ(decode.exitCode(), 0) << decode.readAllStandardError().toStdString();
    spec.destination = root / "preserved.flv";
    const auto conflict = service.add(spec).get();
    ASSERT_TRUE(rtmpPump([&] { return state(conflict).downloaded > 1000; }));
    std::ofstream(spec.destination) << "preserve";
    service.finishRecording(conflict);
    ASSERT_TRUE(rtmpPump([&] { return state(conflict).state == TaskState::NeedsAttention; }));
    EXPECT_EQ(std::filesystem::file_size(spec.destination), 8u);
    spec.destination = root / "cancelled.flv";
    const auto cancelled = service.add(spec).get();
    ASSERT_TRUE(rtmpPump([&] { return state(cancelled).downloaded > 1000; }));
    service.cancel(cancelled);
    ASSERT_TRUE(rtmpPump([&] { return state(cancelled).state == TaskState::Cancelled; }));
    EXPECT_FALSE(std::filesystem::exists(spec.destination));
    EXPECT_FALSE(std::filesystem::exists(root / "parts" / cancelled / "live-recording.tmp"));
}
#endif
