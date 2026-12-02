#include <QTemporaryDir>
#include <gtest/gtest.h>
#include <maskpilot/infrastructure/adapters.h>
#include <sqlite3.h>

using namespace maskpilot;
TEST(MirrorsStorage, MigratesVersion22WithBackupAndRoundTripsVerifiedIdentity) {
    QTemporaryDir temporary;
    ASSERT_TRUE(temporary.isValid());
    const auto root = std::filesystem::canonical(std::filesystem::path(temporary.path().toStdU16String()));
    const auto path = root / "tasks.db";
    Task task;
    task.id = newTaskId();
    task.spec.url = "https://primary.test/a";
    task.spec.destination = root / "a.bin";
    {
        auto repository = makeSqliteRepository(path);
        repository->save(task);
    }
    sqlite3* raw = nullptr;
    ASSERT_EQ(sqlite3_open(path.string().c_str(), &raw), SQLITE_OK);
    std::unique_ptr<sqlite3, decltype(&sqlite3_close)> database(raw, sqlite3_close);
    ASSERT_EQ(
        sqlite3_exec(
            raw,
            "ALTER TABLE tasks DROP COLUMN mirror_options; "
            "ALTER TABLE tasks RENAME COLUMN live_format TO live_format_future; "
            "ALTER TABLE tasks ADD COLUMN live_format INTEGER NOT NULL DEFAULT 0 CHECK(live_format IN(0,1)); "
            "UPDATE tasks SET live_format=live_format_future; "
            "ALTER TABLE tasks DROP COLUMN live_format_future; PRAGMA user_version=22;",
            nullptr, nullptr, nullptr),
        SQLITE_OK);
    database.reset();
    auto repository = makeSqliteRepository(path);
    const auto initial = repository->load();
    ASSERT_EQ(initial.size(), 1u);
    EXPECT_FALSE(hasMirrors(initial[0].spec.mirrors));
    task.spec.expectedSha256 = std::string(64, 'b');
    task.spec.mirrors = {{"https://mirror.test/a"}, 123};
    repository->save(task);
    EXPECT_EQ(repository->load()[0].spec.mirrors, task.spec.mirrors);
    auto invalid = task;
    invalid.spec.expectedSha256.clear();
    EXPECT_THROW(repository->save(invalid), std::exception);
    invalid = task;
    invalid.ownerId = "browser-profile";
    EXPECT_THROW(repository->save(invalid), std::exception);
    EXPECT_EQ(repository->load()[0].spec.mirrors, task.spec.mirrors);
    int backups = 0;
    for (const auto& entry : std::filesystem::directory_iterator(root))
        if (entry.path().filename().string().find(".before-v23-") != std::string::npos) {
            ++backups;
            ASSERT_EQ(sqlite3_open(entry.path().string().c_str(), &raw), SQLITE_OK);
            database.reset(raw);
            sqlite3_stmt* version = nullptr;
            ASSERT_EQ(sqlite3_prepare_v2(raw, "PRAGMA user_version", -1, &version, nullptr), SQLITE_OK);
            ASSERT_EQ(sqlite3_step(version), SQLITE_ROW);
            EXPECT_EQ(sqlite3_column_int(version, 0), 22);
            sqlite3_finalize(version);
            database.reset();
        }
    EXPECT_EQ(backups, 1);
}
TEST(MirrorsStorage, RejectsOversizedAndWrongTypeDatabaseOptionsBeforeDecoding) {
    for (const auto* value : {"CAST(zeroblob(131073) AS TEXT)", "zeroblob(1)"}) {
        QTemporaryDir temporary;
        ASSERT_TRUE(temporary.isValid());
        const auto root =
            std::filesystem::canonical(std::filesystem::path(temporary.path().toStdU16String()));
        const auto path = root / "tasks.db";
        Task task;
        task.id = newTaskId();
        task.spec.url = "https://source.test/a";
        task.spec.destination = root / "a.bin";
        {
            auto repository = makeSqliteRepository(path);
            repository->save(task);
        }
        sqlite3* raw = nullptr;
        ASSERT_EQ(sqlite3_open(path.string().c_str(), &raw), SQLITE_OK);
        std::unique_ptr<sqlite3, decltype(&sqlite3_close)> database(raw, sqlite3_close);
        const auto sql = std::string("UPDATE tasks SET mirror_options=") + value;
        ASSERT_EQ(sqlite3_exec(raw, sql.c_str(), nullptr, nullptr, nullptr), SQLITE_OK);
        database.reset();
        EXPECT_THROW(makeSqliteRepository(path)->load(), std::runtime_error);
    }
}
