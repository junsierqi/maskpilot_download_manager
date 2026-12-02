#include "../../src/infrastructure/src/media/rtmp_protocol.h"
#include "../../src/infrastructure/src/media/rtsp_auth.h"
#include "../../src/infrastructure/src/media/rtsp_protocol.h"
#include "../../src/ui/src/models/task_list_codec.h"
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
namespace {
const QUrl source("rtsp://source.test/live");
const QByteArray sps = QByteArray::fromHex("6742001e89"), pps = QByteArray::fromHex("68ce06e2");
QByteArray sdp(bool audio = true, bool video = true) {
    QByteArray b = "v=0\r\ns=Owned camera\r\na=control:*\r\n";
    if (video)
        b += "m=video 0 RTP/AVP 96\r\na=rtpmap:96 H264/90000\r\na=fmtp:96 "
             "packetization-mode=1;sprop-parameter-sets=" +
             sps.toBase64() + ',' + pps.toBase64() + "\r\na=control:track0\r\n";
    if (audio)
        b +=
            "m=audio 0 RTP/AVP 97\r\na=rtpmap:97 MPEG4-GENERIC/48000/2\r\na=fmtp:97 "
            "mode=AAC-hbr;sizelength=13;indexlength=3;indexdeltalength=3;config=1190\r\na=control:track1\r\n";
    return b;
}
QByteArray rtp(unsigned payload, std::uint16_t seq, std::uint32_t time, const QByteArray& body,
               bool marker = true, std::uint32_t ssrc = 11) {
    return QByteArray(1, static_cast<char>(0x80)) + char(payload | (marker ? 128 : 0)) +
           rtmp::integer(seq, 2) + rtmp::integer(time) + rtmp::integer(ssrc) + body;
}
QByteArray sr(std::uint32_t ssrc, std::uint32_t clock, std::uint32_t seconds = 1000,
              std::uint32_t fraction = 0) {
    return QByteArray::fromHex("80c80006") + rtmp::integer(ssrc) + rtmp::integer(seconds) +
           rtmp::integer(fraction) + rtmp::integer(clock) + QByteArray(8, 0);
}
QByteArray bye(std::uint32_t ssrc) { return QByteArray::fromHex("81cb0001") + rtmp::integer(ssrc); }
std::vector<std::pair<unsigned, std::uint32_t>> tags(const QByteArray& b) {
    std::vector<std::pair<unsigned, std::uint32_t>> out;
    qsizetype at = 13;
    while (at < b.size()) {
        const auto n = rtmp::number(b, at + 1, 3);
        out.emplace_back(rtmp::number(b, at, 1),
                         rtmp::number(b, at + 4, 3) + (rtmp::number(b, at + 7, 1) << 24));
        at += n + 15;
    }
    EXPECT_EQ(at, b.size());
    return out;
}
} // namespace
TEST(Rtsp, BoundedSdpSelectsSupportedTracksAndKeepsExactSameOriginControls) {
    const auto d = rtsp::describe(sdp(), source, {});
    ASSERT_EQ(d.tracks.size(), 2);
    EXPECT_EQ(d.tracks[0].control, QUrl("rtsp://source.test/live/track0"));
    EXPECT_EQ(d.aggregate, source);
    EXPECT_EQ(d.tracks[1].frequency, 48000);
    EXPECT_EQ(d.tracks[1].codec, rtsp::Codec::Aac);
    auto configured = d;
    rtsp::playClocks(configured,
                     "url=rtsp://source.test/live/track0;seq=1;rtptime=4294967295,url=rtsp://source.test/"
                     "live/track1;rtptime=100",
                     source);
    EXPECT_EQ(configured.tracks[0].playClock, 0xffffffffu);
    for (auto bad : {sdp().replace("track0", "rtsp://foreign.test/track"), sdp().replace("H264", "H265"),
                     sdp().replace("config=1190", "config=2b90"), sdp().replace("mode=1", "mode=2"),
                     sdp() + "m=video 0 RTP/AVP 98\r\n", QByteArray(300000, 'x')})
        EXPECT_THROW(rtsp::describe(bad, source, {}), std::exception);
    EXPECT_THROW(rtsp::resolve(source, source, "rtsp://source.test/live%0a"), std::exception);
    EXPECT_THROW(rtsp::resolve(source, source, "rtsp://user:pass@source.test/live"), std::exception);
    EXPECT_THROW(rtsp::describe(sdp(), source, "rtsp://foreign.test/base/"), std::exception);
}
TEST(Rtsp, FragmentedAvcAndStapAggregateProduceOnlyCompleteInitializedFlvUnits) {
    auto d = rtsp::describe(sdp(false), source, {});
    QByteArray output;
    rtsp::Assembly a(d.tracks, [&](const auto& b, bool) {
        output += b;
        return true;
    });
    const auto stap =
        QByteArray(1, 24) + rtmp::integer(sps.size(), 2) + sps + rtmp::integer(pps.size(), 2) + pps;
    a.packet(0, rtp(96, 65534, 100, stap, false));
    a.packet(0, rtp(96, 65535, 100, QByteArray::fromHex("7c858899"), false));
    EXPECT_EQ(tags(output).size(), 0u);
    a.packet(0, rtp(96, 0, 100, QByteArray::fromHex("7c450102"), true));
    a.finish(false);
    ASSERT_EQ(tags(output).size(), 2u);
    EXPECT_EQ(tags(output)[0].first, 9u);
    EXPECT_TRUE(output.contains(QByteArray::fromHex("000000056588990102")));
    a.packet(1, bye(11));
    EXPECT_TRUE(a.ended());
    EXPECT_NO_THROW(a.finish(true));
}
TEST(Rtsp, RtpInfoAndSenderReportsAlignTracksWithoutArrivalTimeGuessing) {
    auto d = rtsp::describe(sdp(), source, {});
    QByteArray output;
    rtsp::Assembly a(d.tracks, [&](const auto& b, bool) {
        output += b;
        return true;
    });
    a.packet(0, rtp(96, 1, 10000, QByteArray::fromHex("658899"), true, 11));
    a.packet(2, rtp(97, 1, 20000, QByteArray::fromHex("00100018010203"), true, 22));
    EXPECT_EQ(output.size(), 13);
    a.packet(1, sr(11, 10000));
    a.packet(3, sr(22, 20000, 1000, 0x40000000));
    a.finish(false);
    const auto units = tags(output);
    ASSERT_EQ(units.size(), 4u);
    EXPECT_EQ(units[0], (std::pair<unsigned, std::uint32_t>{9, 0}));
    EXPECT_EQ(units[2], (std::pair<unsigned, std::uint32_t>{8, 250}));
    EXPECT_THROW(a.packet(3, sr(22, 68000, 1010, 0x40000000)), std::exception);
    d.tracks[0].playClock = 10000;
    d.tracks[1].playClock = 20000;
    QByteArray second;
    rtsp::Assembly clocked(d.tracks, [&](const auto& b, bool) {
        second += b;
        return true;
    });
    clocked.packet(2, rtp(97, 1, 20000, QByteArray::fromHex("00100018010203"), true, 22));
    clocked.packet(0, rtp(96, 1, 10000, QByteArray::fromHex("658899"), true, 11));
    clocked.finish(false);
    for (const auto& unit : tags(second))
        EXPECT_EQ(unit.second, 0u);
}
TEST(Rtsp, G711ExtensionsPaddingAndSequenceTimestampWrapPreserveCompleteAudio) {
    rtsp::Track t;
    t.codec = rtsp::Codec::PcmA;
    t.frequency = 8000;
    t.payload = 8;
    QByteArray out;
    rtsp::Assembly a({t}, [&](const auto& b, bool) {
        out += b;
        return true;
    });
    a.packet(0, rtp(8, 65535, 0xfffffff0, QByteArray(160, static_cast<char>(0xd5))));
    auto packet = rtp(8, 0, 0x90, QByteArray(160, static_cast<char>(0xd5)) + QByteArray::fromHex("00000004"));
    packet[0] = static_cast<char>(0xb0);
    packet.insert(12, QByteArray::fromHex("bede000101020304"));
    a.packet(0, packet);
    a.finish(false);
    const auto parsed = tags(out);
    ASSERT_EQ(parsed.size(), 2u);
    EXPECT_EQ(parsed[1].second, 20u);
}
TEST(Rtsp, LossBadFragmentsClockBoundsAndMissingTracksNeverBecomeAcceptedMedia) {
    const auto video = rtsp::describe(sdp(false), source, {}).tracks;
    rtsp::Assembly partial(video, [](const auto&, bool) { return true; });
    partial.packet(0, rtp(96, 1, 1, QByteArray::fromHex("7c8588"), false));
    EXPECT_THROW(partial.packet(0, rtp(96, 3, 1, QByteArray::fromHex("7c4501"))), std::exception);
    EXPECT_THROW(partial.finish(false), std::exception);
    rtsp::Assembly missingStart(video, [](const auto&, bool) { return true; });
    EXPECT_THROW(missingStart.packet(0, rtp(96, 1, 0, QByteArray::fromHex("7c4501"))), std::exception);
    rtsp::Assembly initialized(video, [](const auto&, bool) { return true; });
    initialized.packet(0, rtp(96, 1, 100, QByteArray::fromHex("6588")));
    EXPECT_THROW(initialized.packet(0, rtp(96, 2, 99, QByteArray::fromHex("4188"))), std::exception);
    const auto d = rtsp::describe(sdp(), source, {});
    rtsp::Assembly clocks(d.tracks, [](const auto&, bool) { return true; });
    clocks.packet(0, rtp(96, 1, 0, QByteArray::fromHex("6588")));
    EXPECT_THROW(clocks.finish(false), std::exception);
    EXPECT_THROW(
        {
            for (unsigned i = 0; i < 1024; ++i)
                clocks.packet(2, rtp(97, static_cast<std::uint16_t>(i), i * 1024,
                                     QByteArray::fromHex("00100018010203"), true, 22));
        },
        std::exception);
    rtsp::Assembly malformed(video, [](const auto&, bool) { return true; });
    EXPECT_THROW(malformed.packet(0, QByteArray(11, 0)), std::exception);
    EXPECT_THROW(malformed.packet(1, QByteArray::fromHex("80c8ffff")), std::exception);
}
TEST(RtspAuth, StandardDigestReferenceAndBoundedChallengesKeepCredentialsPrivate) {
    const auto c = rtsp::credentials("Basic " + QByteArray("Mufasa:Circle Of Life").toBase64().toStdString());
    rtsp::Authentication a(c);
    a.challenge(
        {"Digest realm=\"testrealm@host.com\", nonce=\"dcd98b7102dd2f0e8b11d0f600bfb0c093\", algorithm=MD5"});
    const auto h = a.header("GET", "/dir/index.html");
    EXPECT_TRUE(h.contains("response=\"670fd8c2df070c60b045671b8b24ff02\""));
    EXPECT_FALSE(h.contains("Circle Of Life"));
    a.challenge({"Digest realm=\"owned\", nonce=\"nonce\", algorithm=SHA-256, qop=\"auth,auth-int\""});
    EXPECT_TRUE(a.header("DESCRIBE", "rtsp://source.test/live").contains("nc=00000001"));
    EXPECT_TRUE(a.header("SETUP", "rtsp://source.test/live/track0").contains("nc=00000002"));
    for (auto v : {"Basic !!!", "Basic ", "Bearer private"})
        EXPECT_THROW(rtsp::credentials(v), std::exception);
    EXPECT_THROW(a.challenge({"Digest realm=\"r\", nonce=\"n\", nonce=\"duplicate\""}), std::exception);
    EXPECT_THROW(a.challenge({"Digest realm=\"r\", nonce=\"n\", qop=\"auth-int\""}), std::exception);
    EXPECT_THROW(a.challenge({"Digest realm=\"r\", nonce=\"n\"\r\nInjected: value"}), std::exception);
    rtsp::Authentication anonymous({});
    EXPECT_THROW(anonymous.challenge({"Basic realm=\"owned\""}), std::exception);
}
TEST(RtspUi, BothLanguagesRetainPrivateLoginAndExistingFlvWithoutTaskListAuthority) {
    if (!qEnvironmentVariableIsSet("MASKPILOT_TEST_NATIVE_UI"))
        qputenv("QT_QPA_PLATFORM", "offscreen");
    int argc = 1;
    char name[] = "rtsp-ui";
    char* argv[]{name, nullptr};
    QApplication app(argc, argv);
    QTemporaryDir root;
    ASSERT_TRUE(root.isValid());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, root.path());
    for (bool chinese : {false, true}) {
        DownloadSpec spec;
        spec.url = "rtsps://source.test/live";
        spec.destination = std::filesystem::path(root.path().toStdU16String()) / "record.flv";
        spec.kind = TransferKind::Live;
        spec.live = {LiveFormat::Flv, 17, 2097153};
        spec.authorization = "Basic " + QByteArray("owned-camera:owned-password").toBase64().toStdString();
        EXPECT_TRUE(validateSpec(spec).empty()) << validateSpec(spec);
        AddDownloadDialog dialog(chinese);
        dialog.setSpecification(spec);
        auto* format = dialog.findChild<QComboBox*>("liveFormat");
        auto* user = dialog.findChild<QLineEdit*>("rtspUsername");
        auto* pass = dialog.findChild<QLineEdit*>("rtspPassword");
        ASSERT_NE(format, nullptr);
        ASSERT_NE(user, nullptr);
        ASSERT_NE(pass, nullptr);
        EXPECT_EQ(format->currentIndex(), 4);
        EXPECT_EQ(user->text(), "owned-camera");
        EXPECT_EQ(pass->echoMode(), QLineEdit::Password);
        EXPECT_EQ(dialog.specification().authorization, spec.authorization);
        EXPECT_EQ(dialog.specification().live, spec.live);
        Task task;
        task.spec = dialog.specification();
        task.originAuthenticationRequired = true;
        const auto exported = ui::encodeTaskList({task});
        EXPECT_FALSE(exported.contains("owned-password"));
        EXPECT_FALSE(exported.contains(QByteArray::fromStdString(spec.authorization)));
        const auto imported = ui::decodeTaskList(exported, [](const auto&) { return DownloadSpec{}; });
        ASSERT_EQ(imported.downloads.size(), 1);
        EXPECT_TRUE(imported.downloads[0].authorization.empty());
        EXPECT_FALSE(validateOriginAuthentication(imported.downloads[0], true).empty());
        format->setCurrentIndex(3);
        EXPECT_TRUE(user->isHidden());
        format->setCurrentIndex(4);
        EXPECT_EQ(dialog.specification().live, spec.live);
        auto* tabs = dialog.findChild<QTabWidget*>("downloadOptionsTabs");
        ASSERT_NE(tabs, nullptr);
        for (int i = 0; i < tabs->count(); ++i)
            if (tabs->widget(i)->isAncestorOf(format))
                tabs->setCurrentIndex(i);
        dialog.resize(720, 650);
        dialog.show();
        QCoreApplication::processEvents();
        if (const auto prefix = qEnvironmentVariable("MASKPILOT_RTSP_UI_SCREENSHOT"); !prefix.isEmpty())
            EXPECT_TRUE(dialog.grab().save(prefix + (chinese ? "-zh.png" : "-en.png")));
    }
}

#ifdef MASKPILOT_RTSP_TEST_MUXER
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <fstream>
#include <maskpilot/application/download_service.h>
#include <maskpilot/infrastructure/adapters.h>
#include <thread>
namespace {
bool rtspPump(const std::function<bool()>& condition,
              std::chrono::seconds timeout = std::chrono::seconds(20)) {
    const auto end = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < end) {
        QCoreApplication::processEvents();
        if (condition())
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return condition();
}
struct RtspFeed {
    QProcess process;
    QUrl url;
    explicit RtspFeed(const std::filesystem::path& counter) {
        const auto script =
            std::filesystem::path(__FILE__).parent_path().parent_path() / "integration/rtsp_test.py";
        process.start(MASKPILOT_RTSP_TEST_PYTHON, {QString::fromStdU16String(script.u16string()), "--serve",
                                                   "--muxer", MASKPILOT_RTSP_TEST_MUXER, "--counter",
                                                   QString::fromStdU16String(counter.u16string())});
        if (!process.waitForStarted(10000))
            throw std::runtime_error("Cannot start owned RTSP native source.");
        for (int i = 0; i < 200 && !process.canReadLine(); ++i)
            process.waitForReadyRead(100);
        url = QUrl(QJsonDocument::fromJson(process.readLine()).object()["url"].toString());
        if (!url.isValid() || url.isEmpty())
            throw std::runtime_error("Missing owned RTSP endpoint: " +
                                     process.readAllStandardError().toStdString());
    }
    ~RtspFeed() {
        process.closeWriteChannel();
        if (!process.waitForFinished(3000)) {
            process.kill();
            process.waitForFinished(3000);
        }
    }
};
} // namespace
TEST(RtspNative, ActualTaskPauseFreshResumeFinishCancellationAndPublishRacePreserveCommonControls) {
    int argc = 1;
    char name[] = "rtsp-native";
    char* argv[]{name, nullptr};
    QCoreApplication app(argc, argv);
    QTemporaryDir temp;
    ASSERT_TRUE(temp.isValid());
    const auto root = std::filesystem::canonical(std::filesystem::path(temp.path().toStdU16String()));
    const auto counter = root / "counter.txt";
    RtspFeed feed(counter);
    const auto count = [&] {
        int value = 0;
        std::ifstream(counter) >> value;
        return value;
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
    ASSERT_TRUE(rtspPump(
        [&] { return state(id).downloaded > 1000 || state(id).state == TaskState::NeedsAttention; }));
    ASSERT_GT(state(id).downloaded, 1000) << state(id).error;
    service.pause(id);
    ASSERT_TRUE(rtspPump([&] { return state(id).state == TaskState::Paused; }));
    EXPECT_FALSE(std::filesystem::exists(spec.destination));
    const auto before = count();
    service.resume(id);
    ASSERT_TRUE(rtspPump([&] { return count() > before && state(id).downloaded > 1000; }));
    service.configureLimits(4, 32).get();
    for (int tick = 0; tick < 80; ++tick) {
        QCoreApplication::processEvents();
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    const auto rateBoundary = state(id).downloaded;
    service.configureLimits(4, 0).get();
    ASSERT_TRUE(rtspPump([&] { return state(id).downloaded > rateBoundary + 1000; }, std::chrono::seconds(5)))
        << "Removing an active native stream limit must release an in-flight payload read.";
    service.finishRecording(id);
    ASSERT_TRUE(rtspPump([&] {
        return state(id).state == TaskState::Completed || state(id).state == TaskState::NeedsAttention;
    }));
    ASSERT_EQ(state(id).state, TaskState::Completed) << state(id).error;
    QProcess decode;
    decode.start(MASKPILOT_RTSP_TEST_MUXER,
                 {"-v", "error", "-err_detect", "explode", "-i",
                  QString::fromStdU16String(spec.destination.u16string()), "-f", "null", "-"});
    ASSERT_TRUE(decode.waitForStarted(10000));
    ASSERT_TRUE(decode.waitForFinished(15000));
    EXPECT_EQ(decode.exitCode(), 0) << decode.readAllStandardError().toStdString();
    spec.destination = root / "preserved.flv";
    const auto conflict = service.add(spec).get();
    ASSERT_TRUE(rtspPump([&] { return state(conflict).downloaded > 1000; }));
    std::ofstream(spec.destination) << "preserve";
    service.finishRecording(conflict);
    ASSERT_TRUE(rtspPump([&] { return state(conflict).state == TaskState::NeedsAttention; }));
    EXPECT_EQ(std::filesystem::file_size(spec.destination), 8u);
    spec.destination = root / "cancelled.flv";
    const auto cancelled = service.add(spec).get();
    ASSERT_TRUE(rtspPump([&] { return state(cancelled).downloaded > 1000; }));
    service.cancel(cancelled);
    ASSERT_TRUE(rtspPump([&] { return state(cancelled).state == TaskState::Cancelled; }));
    EXPECT_FALSE(std::filesystem::exists(spec.destination));
    EXPECT_FALSE(std::filesystem::exists(root / "parts" / cancelled / "live-recording.tmp"));
}
#endif
