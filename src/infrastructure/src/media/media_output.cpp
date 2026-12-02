#include "media_output.h"
#include "media_process.h"
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <chrono>
#include <stdexcept>

namespace maskpilot::media_process {
namespace {
#ifdef _WIN32
constexpr auto probeName = "ffprobe.exe";
constexpr auto muxerName = "ffmpeg.exe";
constexpr auto pathCase = Qt::CaseInsensitive;
#else
constexpr auto probeName = "ffprobe";
constexpr auto muxerName = "ffmpeg";
constexpr auto pathCase = Qt::CaseSensitive;
#endif
constexpr qsizetype maximumOutput = 256 * 1024;
QString companion(const DownloadSpec& spec) {
    const auto guard = ownedGuardDirectory();
    const QFileInfo selected(pathString(spec.mediaMuxer));
    const QFileInfo probe(QDir(selected.absolutePath()).filePath(probeName));
    const auto canonical = probe.canonicalFilePath();
    if (!probe.isFile() || !probe.isExecutable() || canonical.isEmpty() ||
        canonical.compare(QFileInfo(pathString(guard / probeName)).canonicalFilePath(), pathCase) == 0 ||
        canonical.compare(QFileInfo(pathString(guard / muxerName)).canonicalFilePath(), pathCase) == 0)
        throw std::runtime_error("Media output verification requires the companion ffprobe executable beside "
                                 "the selected media processor. Repair or locate the complete tools.");
    return canonical;
}
[[noreturn]] void invalid() {
    throw std::runtime_error("Media output verification returned invalid or excessive stream metadata.");
}
} // namespace
void validateOutputProbe(const DownloadSpec& spec) { (void)companion(spec); }
MediaOutputInfo parseOutput(const QByteArray& bytes) {
    if (bytes.isEmpty() || bytes.size() > maximumOutput)
        invalid();
    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(bytes, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject())
        invalid();
    const auto root = document.object();
    if (!root.value("streams").isArray() || !root.value("format").isObject())
        invalid();
    const auto streams = root.value("streams").toArray();
    if (streams.isEmpty() || streams.size() > 64)
        invalid();
    const auto format = root.value("format").toObject().value("format_name");
    if (!format.isString() || format.toString().size() > 128)
        invalid();
    MediaOutputInfo output;
    const auto aliases = format.toString().split(',');
    if (aliases.contains("matroska") || aliases.contains("webm"))
        output.family = MediaOutputFamily::Matroska;
    else if (aliases.contains("mov") || aliases.contains("mp4") || aliases.contains("m4a"))
        output.family = MediaOutputFamily::Mp4;
    else if (aliases.contains("ogg"))
        output.family = MediaOutputFamily::Ogg;
    else if (aliases.contains("mp3"))
        output.family = MediaOutputFamily::Mp3;
    else if (aliases.contains("flac"))
        output.family = MediaOutputFamily::Flac;
    for (const auto& value : streams) {
        if (!value.isObject())
            invalid();
        const auto stream = value.toObject();
        const auto type = stream.value("codec_type");
        if (!type.isString())
            invalid();
        if (type != "video" && type != "audio")
            continue;
        const auto codec = stream.value("codec_name");
        if (!codec.isString() || codec.toString().isEmpty() || codec.toString().size() > 128)
            invalid();
        const auto disposition = stream.value("disposition");
        if (!disposition.isUndefined() && !disposition.isObject())
            invalid();
        const auto attached = disposition.toObject().value("attached_pic");
        if (!attached.isUndefined() &&
            (!attached.isDouble() || (attached.toDouble() != 0 && attached.toDouble() != 1)))
            invalid();
        // Cover art is not a temporal video track.
        if (type == "video" && attached.toInt() == 1)
            continue;
        (type == "video" ? output.videoCodecs : output.audioCodecs).push_back(codec.toString().toStdString());
    }
    return output;
}
MediaOutputInfo inspectOutput(const DownloadSpec& spec, const std::filesystem::path& result,
                              const std::filesystem::path& work, TransferControl& control) {
    const auto realProbe = companion(spec);
    const auto canonicalWork = QFileInfo(pathString(work)).canonicalFilePath();
    if (canonicalWork.isEmpty())
        throw std::runtime_error("Cannot establish the owned media output workspace.");
    auto environment = QProcessEnvironment::systemEnvironment();
    for (const auto& name : environment.keys()) {
        const auto lower = name.toLower();
        if (lower == "http_proxy" || lower == "https_proxy" || lower == "ftp_proxy" || lower == "all_proxy" ||
            lower == "no_proxy" || lower == "ffreport" || lower == "sslkeylogfile" ||
            lower.startsWith("maskpilot_media_"))
            environment.remove(name);
    }
    environment.insert("MASKPILOT_MEDIA_REAL_FFPROBE", QDir::toNativeSeparators(realProbe));
    environment.insert("MASKPILOT_MEDIA_WORK_DIR", QDir::toNativeSeparators(canonicalWork));
    QProcess probe;
    process::OwnedProcessGroup group;
    probe.setProgram(pathString(ownedGuardDirectory() / probeName));
    probe.setArguments({"-v", "error", "-show_entries",
                        "stream=codec_type,codec_name:stream_disposition=attached_pic:format=format_name",
                        "-of", "json", pathString(result)});
    probe.setWorkingDirectory(canonicalWork);
    probe.setProcessEnvironment(environment);
    probe.setProcessChannelMode(QProcess::SeparateChannels);
    group.prepare(probe);
    probe.start();
    probe.closeWriteChannel();
    QByteArray output;
    qsizetype diagnosticSize = 0;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    try {
        while (probe.state() != QProcess::NotRunning) {
            if (control.pause || control.cancel)
                throw std::runtime_error("Media output verification stopped.");
            if (std::chrono::steady_clock::now() >= deadline)
                throw std::runtime_error("Media output verification exceeded its deadline.");
            probe.waitForReadyRead(50);
            output += probe.readAllStandardOutput();
            diagnosticSize += probe.readAllStandardError().size();
            if (output.size() > maximumOutput || diagnosticSize > maximumOutput)
                invalid();
        }
        output += probe.readAllStandardOutput();
        diagnosticSize += probe.readAllStandardError().size();
        if (probe.error() == QProcess::FailedToStart || probe.exitStatus() != QProcess::NormalExit ||
            probe.exitCode() != 0 || diagnosticSize > maximumOutput)
            throw std::runtime_error("Cannot verify actual media output streams. Output was not published.");
        return parseOutput(output);
    } catch (...) {
        group.stop(probe);
        throw;
    }
}
} // namespace maskpilot::media_process
