#include "../../src/infrastructure/src/media/dash_manifest.h"
#include "../../src/ui/src/models/task_list_codec.h"
#include <QDateTime>
#include <gtest/gtest.h>
#include <maskpilot/domain/task.h>

using namespace maskpilot;
namespace {
const QUrl source("https://source.test/live/stream.mpd");
const auto epoch = QDateTime::fromString("2026-12-02T00:00:00Z", Qt::ISODate).toMSecsSinceEpoch();
QByteArray presentation(const QByteArray& content, const QByteArray& attributes = {}) {
    return "<MPD xmlns='urn:mpeg:dash:schema:mpd:2011' " + attributes + ">" + content + "</MPD>";
}
QByteArray adaptation(const QByteArray& addressing, const QByteArray& extra = {}) {
    return "<AdaptationSet contentType='video' mimeType='video/mp4' codecs='avc1.42c00a'>" + addressing +
           "<Representation id='v' bandwidth='100' " + extra + "/></AdaptationSet>";
}
QByteArray simple(const QByteArray& attributes = {},
                  const QByteArray& timeline = "<S t='0' d='1000' r='9'/>") {
    return presentation("<Period id='p'>" +
                            adaptation("<SegmentTemplate timescale='1000' "
                                       "initialization='init-$RepresentationID$.mp4' media='$Time$.m4s' " +
                                       attributes + "><SegmentTimeline>" + timeline +
                                       "</SegmentTimeline></SegmentTemplate>") +
                            "</Period>",
                        "type='dynamic' availabilityStartTime='2026-12-02T00:00:00Z'");
}
live::DashManifest parse(const QByteArray& xml, std::int64_t age = 10000,
                         const std::vector<std::string>& selected = {}) {
    return live::parseDash(xml, source, source, {}, epoch + age, selected);
}
} // namespace
TEST(DashLive, InheritedTemplatesSelectAndLockRepresentationsWithExactUnits) {
    auto xml = presentation(
        "<BaseURL>assets/</BaseURL><Period id='p'><SegmentTemplate timescale='1000' "
        "startNumber='5' initialization='init-$RepresentationID$.mp4' "
        "media='segment-$RepresentationID$-$Number%05d$.m4s'>"
        "<SegmentTimeline><S t='0' d='1000' r='9'/></SegmentTimeline></SegmentTemplate>"
        "<AdaptationSet mimeType='video/mp4' codecs='avc1.42c00a'><Representation id='low' bandwidth='1'/>"
        "<Representation id='high' bandwidth='2'/></AdaptationSet>"
        "<AdaptationSet mimeType='audio/mp4' codecs='mp4a.40.2'><Representation id='audio' bandwidth='1'/>"
        "</AdaptationSet></Period>",
        "type='dynamic' availabilityStartTime='2026-12-02T00:00:00Z' minimumUpdatePeriod='PT0.25S'");
    const auto value = parse(xml);
    ASSERT_EQ(value.tracks.size(), 2u);
    EXPECT_EQ(value.tracks[0].id, "high");
    EXPECT_TRUE(value.tracks[1].audio);
    EXPECT_TRUE(value.tracks[0].numbered);
    ASSERT_EQ(value.tracks[0].units.size(), 10u);
    EXPECT_EQ(value.tracks[0].units.front().source.url,
              QUrl("https://source.test/live/assets/segment-high-00005.m4s"));
    EXPECT_EQ(value.tracks[0].units.back().endUs, 10000000);
    EXPECT_EQ(value.refreshMilliseconds, 250);
    EXPECT_EQ(parse(xml, 10000, {"low", "audio"}).tracks[0].id, "low");
    EXPECT_THROW(parse(xml, 10000, {"missing", "audio"}), std::exception);
}
TEST(DashLive, TimeAddressingPtoNegativeRepeatAndFixedDurationAvailability) {
    auto value = parse(
        simple("presentationTimeOffset='5000'", "<S t='5000' d='1000' r='-1'/><S t='8000' d='1000' r='2'/>"));
    ASSERT_EQ(value.tracks[0].units.size(), 6u);
    EXPECT_FALSE(value.tracks[0].numbered);
    EXPECT_EQ(value.tracks[0].units.front().startUs, 0);
    EXPECT_EQ(value.tracks[0].units.front().source.url, QUrl("https://source.test/live/5000.m4s"));
    const auto fixed = presentation(
        "<Period>" +
            adaptation("<SegmentTemplate timescale='1000' duration='1000' "
                       "media='$Number$.m4s' initialization='init.mp4'/>") +
            "</Period>",
        "type='dynamic' availabilityStartTime='2026-12-02T00:00:00Z' timeShiftBufferDepth='PT2S'");
    value = parse(fixed, 4500);
    ASSERT_EQ(value.tracks[0].units.size(), 2u);
    EXPECT_EQ(value.tracks[0].units[0].number, 3);
    EXPECT_EQ(value.tracks[0].units[1].endUs, 4000000);
}
TEST(DashLive, StaticSegmentListRetainsExactRangesAndStopsAtEnd) {
    const auto value =
        parse(presentation("<Period>" +
                               adaptation("<SegmentList timescale='1000' duration='1000'><Initialization "
                                          "sourceURL='all.mp4' range='0-9'/>"
                                          "<SegmentURL media='all.mp4' mediaRange='10-19'/><SegmentURL "
                                          "media='all.mp4' mediaRange='20-29'/>"
                                          "</SegmentList>") +
                               "</Period>",
                           "type='static' mediaPresentationDuration='PT2S'"));
    EXPECT_TRUE(value.ended);
    ASSERT_EQ(value.tracks[0].units.size(), 2u);
    ASSERT_TRUE(value.tracks[0].initialization->range);
    EXPECT_EQ(value.tracks[0].initialization->range->length, 10);
    EXPECT_EQ(value.tracks[0].units[1].source.range, (live::ByteRange{20, 10}));
}
TEST(DashLive, LongClockExpansionIsBoundedAndArithmeticCannotWrap) {
    const auto value = parse(
        simple({}, "<S t='0' d='1000' r='9999999'/><S t='10000000000' d='1000' r='-1'/>"), 10000010000LL);
    ASSERT_EQ(value.tracks[0].units.size(), 8192u);
    EXPECT_EQ(value.tracks[0].units.back().endUs, 10000010000000LL);
    EXPECT_THROW(parse(simple({}, "<S d='1000' r='9007199254740991'/>")), std::exception);
    auto padded = simple();
    padded.replace("media='$Time$.m4s'", "media='$Number%04294967297d$.m4s'");
    EXPECT_THROW(parse(padded), std::exception);
    auto longBase = simple();
    longBase.replace("<Period id='p'>",
                     QByteArray("<BaseURL>") + QByteArray(5000, 'a') + "/</BaseURL><Period id='p'>");
    longBase.replace("media='$Time$.m4s'", QByteArray("media='") + QByteArray(5000, 'b') + "/$Time$.m4s'");
    EXPECT_THROW(parse(longBase), std::exception);
    auto expanded = simple({}, "<S t='0' d='1000' r='8191'/>");
    expanded.replace("<Period id='p'>",
                     QByteArray("<BaseURL>") + QByteArray(1000, 'a') + "/</BaseURL><Period id='p'>");
    EXPECT_THROW(parse(expanded, 8192000), std::exception);
}
TEST(DashLive, RejectsEncryptedAmbiguousUnsafeAndDiscontinuousMetadata) {
    for (auto xml :
         {QByteArray("<!DOCTYPE MPD [<!ENTITY x SYSTEM 'file:///private'>]>") + simple(),
          QByteArray(1024 * 1024 + 1, 'x'), simple({}, "<S d='0'/>"),
          simple({}, "<S t='0' d='1000'/><S t='2000' d='1000'/>"), simple({}, "<S t='0' d='1000' r='-2'/>"),
          presentation("<Period/><Period/>"), presentation("<Period><ContentProtection/></Period>"),
          presentation("<Period><SegmentBase/></Period>"), simple("availabilityTimeOffset='1'"),
          simple("availabilityTimeComplete='false'")})
        EXPECT_THROW(parse(xml), std::exception);
    auto foreign = simple();
    foreign.replace("media='$Time$.m4s'", "media='https://cdn.test/$Time$.m4s'");
    EXPECT_THROW(parse(foreign), std::exception);
    MediaOriginAccess approval;
    approval.origin = "https://cdn.test:443";
    EXPECT_NO_THROW(live::parseDash(foreign, source, source, {approval}, epoch + 10000));
    for (const auto* unsafe :
         {"file:///private", "https://user:secret@source.test/$Time$", "a.m4s#fragment"}) {
        auto invalid = simple();
        invalid.replace("media='$Time$.m4s'", QByteArray("media='") + unsafe + "'");
        EXPECT_THROW(parse(invalid), std::exception);
    }
}
TEST(DashLive, DomainAndStrictTaskListRetainModeButRefuseWrongContainerAndFutureFormat) {
    Task task;
    task.id = newTaskId();
    task.spec.kind = TransferKind::Live;
    task.spec.live.format = LiveFormat::Dash;
    task.spec.url = "https://source.test/stream.mpd";
    task.spec.destination = "recording.mp4";
    EXPECT_TRUE(validateSpec(task.spec).empty());
    auto encoded = ui::encodeTaskList({task});
    const auto decoded = ui::decodeTaskList(encoded, [](const auto&) { return DownloadSpec{}; });
    ASSERT_EQ(decoded.downloads.size(), 1u);
    EXPECT_EQ(decoded.downloads[0].live.format, LiveFormat::Dash);
    task.spec.destination = "recording.flv";
    EXPECT_FALSE(validateSpec(task.spec).empty());
    encoded.replace("\"format\":2", "\"format\":3");
    EXPECT_THROW(ui::decodeTaskList(encoded, [](const auto&) { return DownloadSpec{}; }), std::exception);
}
#ifdef MASKPILOT_DASH_TEST_MUXER
#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <fstream>
#include <maskpilot/application/download_service.h>
#include <maskpilot/infrastructure/adapters.h>
#include <thread>

namespace {
bool dashPump(const std::function<bool()>& condition) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (std::chrono::steady_clock::now() < deadline) {
        QCoreApplication::processEvents();
        if (condition())
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return condition();
}
struct DashFeed {
    QProcess process;
    QUrl url;
    DashFeed() {
        const auto script =
            std::filesystem::path(__FILE__).parent_path().parent_path() / "integration/dash_live_test.py";
        process.start(MASKPILOT_DASH_TEST_PYTHON, {QString::fromStdU16String(script.u16string()), "--serve",
                                                   "--muxer", MASKPILOT_DASH_TEST_MUXER});
        if (!process.waitForStarted(10000))
            throw std::runtime_error("Cannot start owned native DASH fixture.");
        for (int tick = 0; tick < 200 && !process.canReadLine(); ++tick)
            process.waitForReadyRead(100);
        url = QUrl(QJsonDocument::fromJson(process.readLine()).object()["url"].toString());
        if (!url.isValid() || url.isEmpty()) {
            const auto diagnostic = process.readAllStandardError().toStdString();
            process.closeWriteChannel();
            if (!process.waitForFinished(3000)) {
                process.kill();
                process.waitForFinished(3000);
            }
            throw std::runtime_error("No owned native DASH endpoint: " + diagnostic);
        }
    }
    ~DashFeed() {
        process.closeWriteChannel();
        if (!process.waitForFinished(3000)) {
            process.kill();
            process.waitForFinished(3000);
        }
    }
    int received() const {
        QTcpSocket socket;
        socket.connectToHost(url.host(), static_cast<quint16>(url.port()));
        if (!socket.waitForConnected(3000))
            throw std::runtime_error("Cannot inspect owned fixture counters.");
        socket.write("GET /stats HTTP/1.1\r\nHost: fixture\r\nConnection: close\r\n\r\n");
        socket.waitForBytesWritten(3000);
        QByteArray bytes;
        while (socket.waitForReadyRead(3000))
            bytes += socket.readAll();
        bytes += socket.readAll();
        const auto header = bytes.indexOf("\r\n\r\n");
        if (header < 0)
            throw std::runtime_error("Missing owned fixture response.");
        return QJsonDocument::fromJson(bytes.mid(header + 4)).object()["media"].toInt();
    }
};
} // namespace
TEST(DashLiveNative, PauseResumeExplicitFinishCancellationAndPublicationRaceUseTheExistingService) {
    int argc = 1;
    char name[] = "dash-native";
    char* argv[]{name, nullptr};
    QCoreApplication app(argc, argv);
    DashFeed feed;
    QTemporaryDir temporary;
    ASSERT_TRUE(temporary.isValid());
    const auto root = std::filesystem::canonical(std::filesystem::path(temporary.path().toStdU16String()));
    DownloadService service(makeSqliteRepository(root / "tasks.db"), makeUnifiedTransferFactory(),
                            root / "parts");
    DownloadSpec spec;
    spec.url = feed.url.toEncoded().toStdString();
    spec.destination = root / "record.mp4";
    spec.kind = TransferKind::Live;
    spec.live.format = LiveFormat::Dash;
    spec.live.durationSeconds = 20;
    spec.mediaMuxer = std::filesystem::path(MASKPILOT_DASH_TEST_MUXER);
    const auto state = [&](const std::string& id) {
        for (const auto& task : service.snapshot())
            if (task.id == id)
                return task;
        return Task{};
    };
    const auto id = service.add(spec).get();
    ASSERT_TRUE(dashPump(
        [&] { return state(id).downloaded > 1000 || state(id).state == TaskState::NeedsAttention; }));
    ASSERT_GT(state(id).downloaded, 1000) << state(id).error;
    service.pause(id);
    ASSERT_TRUE(dashPump([&] { return state(id).state == TaskState::Paused; }));
    EXPECT_FALSE(std::filesystem::exists(spec.destination));
    const auto before = feed.received();
    service.resume(id);
    ASSERT_TRUE(dashPump([&] { return feed.received() > before && state(id).downloaded > 1000; }));
    service.finishRecording(id);
    ASSERT_TRUE(dashPump([&] {
        return state(id).state == TaskState::Completed || state(id).state == TaskState::NeedsAttention;
    }));
    ASSERT_EQ(state(id).state, TaskState::Completed) << state(id).error;
    EXPECT_GT(std::filesystem::file_size(spec.destination), 1000u);
    QProcess decode;
    decode.start(MASKPILOT_DASH_TEST_MUXER,
                 {"-v", "error", "-err_detect", "explode", "-i",
                  QString::fromStdU16String(spec.destination.u16string()), "-f", "null", "-"});
    ASSERT_TRUE(decode.waitForStarted(10000));
    ASSERT_TRUE(decode.waitForFinished(15000));
    EXPECT_EQ(decode.exitCode(), 0) << decode.readAllStandardError().toStdString();
    spec.destination = root / "preserved.mp4";
    const auto conflict = service.add(spec).get();
    ASSERT_TRUE(dashPump([&] { return state(conflict).downloaded > 1000; }));
    std::ofstream(spec.destination) << "preserve";
    service.finishRecording(conflict);
    ASSERT_TRUE(dashPump([&] { return state(conflict).state == TaskState::NeedsAttention; }));
    EXPECT_EQ(std::filesystem::file_size(spec.destination), 8u);
    spec.destination = root / "cancelled.mp4";
    const auto cancelled = service.add(spec).get();
    ASSERT_TRUE(dashPump([&] { return state(cancelled).downloaded > 1000; }));
    service.cancel(cancelled);
    ASSERT_TRUE(dashPump([&] { return state(cancelled).state == TaskState::Cancelled; }));
    EXPECT_FALSE(std::filesystem::exists(spec.destination));
    EXPECT_FALSE(std::filesystem::exists(root / "parts" / cancelled / "live-recording.tmp"));
}
#endif
