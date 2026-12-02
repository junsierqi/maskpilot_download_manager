#include <QTemporaryDir>
#include <algorithm>
#include <fstream>
#include <gtest/gtest.h>
#include <maskpilot/infrastructure/adapters.h>
#include <sqlite3.h>

using namespace maskpilot;
namespace {
using Database = std::unique_ptr<sqlite3, decltype(&sqlite3_close)>;
Database openDashStore(const std::filesystem::path& path) {
    sqlite3* raw = nullptr;
    if (sqlite3_open(path.string().c_str(), &raw) != SQLITE_OK) {
        sqlite3_close(raw);
        throw std::runtime_error("Cannot open owned DASH store fixture.");
    }
    return Database(raw, sqlite3_close);
}
int scalar(sqlite3* database, const char* sql) {
    sqlite3_stmt* raw = nullptr;
    if (sqlite3_prepare_v2(database, sql, -1, &raw, nullptr) != SQLITE_OK)
        throw std::runtime_error("Cannot query owned DASH fixture.");
    std::unique_ptr<sqlite3_stmt, decltype(&sqlite3_finalize)> statement(raw, sqlite3_finalize);
    if (sqlite3_step(raw) != SQLITE_ROW)
        throw std::runtime_error("Missing owned DASH fixture row.");
    return sqlite3_column_int(raw, 0);
}
void version23(const std::filesystem::path& path) {
    const auto directory =
        std::filesystem::path(__FILE__).parent_path().parent_path().parent_path() / "database/migrations";
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(directory))
        if (entry.path().extension() == ".sql" &&
            std::stoi(entry.path().filename().string().substr(0, 4)) <= 23)
            files.push_back(entry.path());
    std::sort(files.begin(), files.end());
    auto database = openDashStore(path);
    for (const auto& file : files) {
        std::ifstream input(file);
        if (!input)
            throw std::runtime_error("Cannot read a released schema fixture.");
        const std::string sql((std::istreambuf_iterator<char>(input)), {});
        if (sqlite3_exec(database.get(), sql.c_str(), nullptr, nullptr, nullptr) != SQLITE_OK)
            throw std::runtime_error("Cannot construct released schema23 fixture: " +
                                     file.filename().string());
    }
    const auto sql =
        "INSERT INTO tasks(id,url,destination,category,referrer,user_agent,proxy,expected_sha256,"
        "connections,priority,max_retries,speed_limit,scheduled_at,stop_at,state,downloaded,total,created_at,"
        "updated_at,retries,resumable,error,kind,live_format,live_duration,live_max_bytes) VALUES('" +
        std::string(32, 'b') +
        "','https://source.test/live.flv','record.flv','General','','MaskPilot','','',"
        "4,0,3,0,0,0,5,123,456,1,1,0,1,'',5,1,7,2097152)";
    if (sqlite3_exec(database.get(), sql.c_str(), nullptr, nullptr, nullptr) != SQLITE_OK)
        throw std::runtime_error("Cannot seed released DASH predecessor.");
}
} // namespace
TEST(DashLiveStorage, MigratesReleasedVersion23AndKeepsColumnIdentitiesAndOriginalBackup) {
    QTemporaryDir temporary;
    ASSERT_TRUE(temporary.isValid());
    const auto root = std::filesystem::canonical(std::filesystem::path(temporary.path().toStdU16String()));
    const auto path = root / "tasks.db";
    ASSERT_NO_THROW(version23(path));
    {
        auto repository = makeSqliteRepository(path);
        const auto old = repository->load();
        ASSERT_EQ(old.size(), 1u);
        EXPECT_EQ(old[0].spec.live.format, LiveFormat::Flv);
        EXPECT_EQ(old[0].spec.live.durationSeconds, 7);
        EXPECT_EQ(old[0].spec.live.maxBytes, 2097152);
        EXPECT_EQ(old[0].downloaded, 123);
        EXPECT_EQ(old[0].total, 456);
        EXPECT_FALSE(hasMirrors(old[0].spec.mirrors));
        Task task;
        task.id = newTaskId();
        task.spec.url = "https://source.test/live.mpd";
        task.spec.destination = root / "record.mp4";
        task.spec.kind = TransferKind::Live;
        task.spec.live.format = LiveFormat::Dash;
        task.spec.live.durationSeconds = 9;
        repository->save(task);
        bool found = false;
        for (const auto& loaded : repository->load())
            if (loaded.id == task.id) {
                found = true;
                EXPECT_EQ(loaded.spec.live, task.spec.live);
                EXPECT_EQ(loaded.spec.destination, task.spec.destination);
            }
        EXPECT_TRUE(found);
    }
    auto current = openDashStore(path);
    EXPECT_EQ(scalar(current.get(), "PRAGMA user_version"), 24);
    EXPECT_EQ(scalar(current.get(), "SELECT cid FROM pragma_table_info('tasks') WHERE name='live_format'"),
              79);
    EXPECT_EQ(scalar(current.get(), "SELECT count(*) FROM tasks"), 2);
    int backups = 0;
    for (const auto& entry : std::filesystem::directory_iterator(root))
        if (entry.path().filename().string().find(".before-v24-") != std::string::npos) {
            ++backups;
            const auto original = openDashStore(entry.path());
            EXPECT_EQ(scalar(original.get(), "PRAGMA user_version"), 23);
            EXPECT_EQ(scalar(original.get(), "SELECT count(*) FROM tasks"), 1);
            EXPECT_EQ(scalar(original.get(), "SELECT live_format FROM tasks"), 1);
            EXPECT_EQ(scalar(original.get(), "SELECT downloaded FROM tasks"), 123);
        }
    EXPECT_EQ(backups, 1);
    ASSERT_EQ(sqlite3_exec(current.get(), "PRAGMA user_version=25", nullptr, nullptr, nullptr), SQLITE_OK);
    current.reset();
    EXPECT_THROW(makeSqliteRepository(path), std::runtime_error);
}
TEST(DashLiveStorage, FailedConstraintMigrationRollsBackAndRetryPreservesOriginalRows) {
    QTemporaryDir temporary;
    ASSERT_TRUE(temporary.isValid());
    const auto root = std::filesystem::canonical(std::filesystem::path(temporary.path().toStdU16String()));
    const auto path = root / "tasks.db";
    ASSERT_NO_THROW(version23(path));
    {
        auto database = openDashStore(path);
        ASSERT_EQ(sqlite3_exec(database.get(),
                               "CREATE TRIGGER deny_upgrade BEFORE UPDATE ON tasks "
                               "BEGIN SELECT RAISE(ABORT,'owned migration refusal'); END",
                               nullptr, nullptr, nullptr),
                  SQLITE_OK);
    }
    EXPECT_THROW(makeSqliteRepository(path), std::runtime_error);
    {
        auto database = openDashStore(path);
        EXPECT_EQ(scalar(database.get(), "PRAGMA user_version"), 23);
        EXPECT_EQ(scalar(database.get(),
                         "SELECT count(*) FROM pragma_table_info('tasks') WHERE name='live_format_legacy'"),
                  0);
        EXPECT_EQ(scalar(database.get(), "SELECT live_format FROM tasks"), 1);
        ASSERT_EQ(sqlite3_exec(database.get(), "DROP TRIGGER deny_upgrade", nullptr, nullptr, nullptr),
                  SQLITE_OK);
    }
    const auto old = makeSqliteRepository(path)->load();
    ASSERT_EQ(old.size(), 1u);
    EXPECT_EQ(old[0].spec.live.format, LiveFormat::Flv);
    EXPECT_EQ(old[0].downloaded, 123);
}
