#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <fstream>
#include <gtest/gtest.h>
#include <maskpilot/application/download_service.h>
#include <maskpilot/infrastructure/adapters.h>
#include <thread>

using namespace maskpilot;
namespace {
struct DirectoryFixture {
    QProcess process;
    std::string url;
    std::filesystem::path ca;
    explicit DirectoryFixture(const char* mode) {
        const auto script =
            std::filesystem::path(__FILE__).parent_path().parent_path() / "support" / "ftp_fixture.py";
        process.start("python", {QString::fromStdU16String(script.u16string()), "--serve-directory", mode});
        if (!process.waitForStarted(10000))
            throw std::runtime_error("Directory fixture failed to start.");
        for (int n = 0; n < 100 && !process.canReadLine(); ++n)
            process.waitForReadyRead(100);
        const auto metadata = QJsonDocument::fromJson(process.readLine()).object();
        url = metadata["url"].toString().toStdString();
        ca = std::filesystem::path(metadata["ca"].toString().toStdU16String());
        if (url.empty())
            throw std::runtime_error("Directory fixture did not provide a URL: " +
                                     process.readAllStandardError().toStdString());
    }
    ~DirectoryFixture() {
        process.closeWriteChannel();
        if (!process.waitForFinished(3000)) {
            process.kill();
            process.waitForFinished(3000);
        }
    }
};
std::string content(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(input), {}};
}
} // namespace
TEST(FtpDirectoryNative, NestedPlainAndBothTlsModesTransferAndPersist) {
    for (const auto* mode : {"plain", "explicit", "implicit"}) {
        SCOPED_TRACE(mode);
        DirectoryFixture fixture(mode);
        QTemporaryDir temporary;
        ASSERT_TRUE(temporary.isValid());
        const auto root =
            std::filesystem::canonical(std::filesystem::path(temporary.path().toStdU16String()));
        DownloadSpec spec;
        spec.url = fixture.url;
        spec.destination = root / "tree";
        spec.ftpExplicitTls = std::string(mode) == "explicit";
        spec.ftpCaBundle = fixture.ca;
        spec.ftpUsername = "ftp-fixture-user";
        spec.ftpPassword = "ftp-fixture-password-private";
        auto files = makeFtpDirectoryInspector()(spec, {});
        ASSERT_EQ(files.size(), 3);
        EXPECT_FALSE(std::filesystem::exists(spec.destination));
        for (const auto& file : files) {
            EXPECT_TRUE(file.startPaused);
            EXPECT_EQ(file.ftpPassword, spec.ftpPassword);
            EXPECT_EQ(file.ftpExplicitTls, spec.ftpExplicitTls);
            EXPECT_EQ(file.ftpCaBundle, spec.ftpCaBundle);
        }
        const auto database = root / "tasks.db";
        {
            DownloadService service(makeSqliteRepository(database), makeUnifiedTransferFactory(),
                                    root / "parts");
            std::vector<std::string> ids;
            for (const auto& file : files)
                ids.push_back(service.add(file).get());
            for (const auto& task : service.snapshot())
                EXPECT_EQ(task.state, TaskState::Paused);
            EXPECT_FALSE(std::filesystem::exists(spec.destination));
            for (const auto& id : ids)
                service.resume(id);
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
            while (std::chrono::steady_clock::now() < deadline) {
                const auto tasks = service.snapshot();
                if (std::all_of(tasks.begin(), tasks.end(), [](const auto& t) {
                        return isTerminal(t.state) || t.state == TaskState::NeedsAttention;
                    }))
                    break;
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            for (const auto& task : service.snapshot())
                EXPECT_EQ(task.state, TaskState::Completed) << task.error;
            EXPECT_EQ(content(root / "tree" / "a file.bin"), "root-file");
            EXPECT_EQ(content(root / "tree" / "sub" / std::filesystem::path(u8"中文.bin")), "nested-file");
            EXPECT_TRUE(std::filesystem::exists(root / "tree" / "sub" / "empty.bin"));
            EXPECT_EQ(std::filesystem::file_size(root / "tree" / "sub" / "empty.bin"), 0);
        }
        const auto tasks = makeSqliteRepository(database)->load();
        ASSERT_EQ(tasks.size(), 3);
        for (const auto& task : tasks) {
            EXPECT_TRUE(task.spec.ftpUsername.empty());
            EXPECT_TRUE(task.spec.ftpPassword.empty());
        }
    }
}
TEST(FtpDirectoryNative, FailedCancelledAndUntrustedTreesNeverCreateOutput) {
    DirectoryFixture fixture("plain");
    QTemporaryDir temporary;
    DownloadSpec spec;
    spec.url = fixture.url;
    spec.destination =
        std::filesystem::canonical(std::filesystem::path(temporary.path().toStdU16String())) / "untouched";
    const auto inspector = makeFtpDirectoryInspector();
    for (const auto* directory : {"unsafe/", "linked/", "oversized/", "deep/", "missing/", "many/"}) {
        auto bad = spec;
        bad.url = spec.url.substr(0, spec.url.size() - 5) + directory;
        EXPECT_THROW(inspector(bad, {}), std::exception);
        EXPECT_FALSE(std::filesystem::exists(spec.destination));
    }
    std::stop_source cancelled;
    cancelled.request_stop();
    EXPECT_THROW(inspector(spec, cancelled.get_token()), std::runtime_error);
    {
        auto slow = spec;
        slow.url = spec.url.substr(0, spec.url.size() - 5) + "slow/";
        std::stop_source source;
        std::jthread cancel([&] {
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            source.request_stop();
        });
        const auto start = std::chrono::steady_clock::now();
        EXPECT_THROW(inspector(slow, source.get_token()), std::runtime_error);
        EXPECT_LT(std::chrono::steady_clock::now() - start, std::chrono::seconds(3));
    }
    auto bad = spec;
    bad.proxy = "http://127.0.0.1:1";
    EXPECT_THROW(inspector(bad, {}), std::runtime_error);
    bad = spec;
    bad.ftpUsername = "ftp-fixture-user";
    bad.ftpPassword = "wrong";
    EXPECT_THROW(inspector(bad, {}), std::runtime_error);
    EXPECT_FALSE(std::filesystem::exists(spec.destination));
    DirectoryFixture secure("explicit");
    bad = spec;
    bad.url = secure.url;
    bad.ftpExplicitTls = true;
    EXPECT_THROW(inspector(bad, {}), std::runtime_error);
    EXPECT_FALSE(std::filesystem::exists(spec.destination));
    auto blocked = spec;
    blocked.destination = spec.destination.parent_path() / "blocked";
    std::filesystem::create_directories(blocked.destination);
    {
        std::ofstream output(blocked.destination / "sub");
        output << "keep";
    }
    EXPECT_THROW(inspector(blocked, {}), std::invalid_argument);
    EXPECT_EQ(content(blocked.destination / "sub"), "keep");
    EXPECT_FALSE(std::filesystem::exists(blocked.destination / "a file.bin"));
}
