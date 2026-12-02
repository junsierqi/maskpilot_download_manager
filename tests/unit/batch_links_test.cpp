#include "../../src/ui/src/models/batch_links.h"
#include <gtest/gtest.h>

using namespace maskpilot::ui;
TEST(BatchLinks, ExistingProtocolsAndDuplicatesAreExplicit) {
    const auto result = parseBatchLinks(
        "HTTPS://example.invalid/a\nsftp://example.invalid/b\nftp://example.invalid/c\n"
        "ftps://example.invalid/d\nmagnet:?xt=urn:btih:0123456789012345678901234567890123456789\n"
        "ed2k://|file|x.bin|3|a448017aaf21d8525fc10ae87aa6729d|/\n"
        "torrent:/tmp/owned torrent.torrent\nhttps://example.invalid/a");
    EXPECT_EQ(result.links.size(), 7);
    EXPECT_EQ(result.duplicates, 1);
    EXPECT_TRUE(result.issues.isEmpty());
    EXPECT_EQ(result.links.front(), "https://example.invalid/a");
}
TEST(BatchLinks, NumericTemplatesRetainPaddingAndRejectOverflow) {
    const auto result =
        parseBatchLinks("https://example.invalid/f{007..009}.bin\n"
                        "https://example.invalid/f{18446744073709551616..18446744073709551617}\n"
                        "https://example.invalid/f{9..1}\n"
                        "https://example.invalid/f{1..1001}");
    ASSERT_EQ(result.links.size(), 3);
    EXPECT_EQ(result.links.back(), "https://example.invalid/f009.bin");
    EXPECT_EQ(result.issues.size(), 3);
}
TEST(BatchLinks, AggregateLimitNeverSilentlyTruncates) {
    const auto exact = parseBatchLinks("https://example.invalid/{000..999}");
    ASSERT_EQ(exact.links.size(), 1000);
    const auto excess = parseBatchLinks("https://example.invalid/{000..999}\nhttps://other.invalid/a");
    EXPECT_TRUE(excess.rejected);
    EXPECT_TRUE(excess.links.isEmpty());
    EXPECT_FALSE(excess.issues.isEmpty());
}
TEST(BatchLinks, InvalidSourcesAndCredentialsAreNotEchoed) {
    const auto result = parseBatchLinks("https://login:secret@example.invalid/a\n"
                                        "sftp://user@example.invalid/b\nunsupported://host/a\n"
                                        "ed2k://|file|bad name|3|a448017aaf21d8525fc10ae87aa6729d|/");
    EXPECT_TRUE(result.links.isEmpty());
    EXPECT_EQ(result.issues.size(), 4);
    EXPECT_FALSE(result.issues.join('\n').contains("secret"));
}
TEST(BatchLinks, InputBudgetIsBoundedBeforeExpansion) {
    EXPECT_TRUE(parseBatchLinks(QString(4 * 1024 * 1024 + 1, 'x')).rejected);
    EXPECT_TRUE(parseBatchLinks(QString(10001, '\n')).rejected);
    EXPECT_TRUE(parseBatchLinks(QString(10000, '\n')).rejected);
    EXPECT_TRUE(normalizedDownloadSource(" unknown://host ").isEmpty());
}
