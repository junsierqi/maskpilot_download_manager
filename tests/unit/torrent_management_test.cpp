#include <gtest/gtest.h>
#include <limits>
#include <maskpilot/domain/task.h>

using namespace maskpilot;
TEST(TorrentManagement, StrictListsAndCombinedAuthorityAreBounded) {
    EXPECT_EQ(parseTorrentTrackerList(
                  "# comment\r\n https://tracker.test/announce \n\nhttps://tracker.test/announce\n"),
              (std::vector<std::string>{"https://tracker.test/announce"}));
    EXPECT_EQ(parseTorrentTrackerList("udp://tracker.test:80/announce").size(), 1U);
    for (const auto* value : {"file:///a", "http://user:secret@host.test/a", "http://a.test/a#b",
                              "http://a.test/a b", "udp://host.test/a", "udp://[::1]/a"}) {
        EXPECT_THROW(parseTorrentTrackerList(value), std::invalid_argument) << value;
    }
    EXPECT_THROW(parseTorrentTrackerList(std::string("http://a.test/\0b", 16)), std::invalid_argument);
    EXPECT_THROW(parseTorrentTrackerList("udp://tracker.test:80/announce", true), std::invalid_argument);
    std::string many;
    for (int i = 0; i < 257; ++i)
        many += "https://t" + std::to_string(i) + ".test/announce\n";
    EXPECT_THROW(parseTorrentTrackerList(many), std::invalid_argument);
    EXPECT_THROW(parseTorrentTrackerList(many, true), std::invalid_argument);
    TorrentOptions policy;
    policy.trackers = {"https://manual.test/a"};
    EXPECT_EQ(effectiveTorrentTrackers(policy, {"https://original.test/a"},
                                       {"https://manual.test/a", "https://feed.test/a"}),
              (std::vector<std::string>{"https://original.test/a", "https://manual.test/a",
                                        "https://feed.test/a"}));
    policy.replaceTrackers = true;
    EXPECT_EQ(effectiveTorrentTrackers(policy, {"https://original.test/a"}, {}), policy.trackers);
    policy.trackers.clear();
    EXPECT_TRUE(effectiveTorrentTrackers(policy, {"https://original.test/a"}, {}).empty());
    policy.trackerRefreshMinutes = 0;
    EXPECT_FALSE(validateTorrentManagement(policy).empty());
    DownloadSpec spec;
    spec.url = "https://example.test/a";
    spec.destination = "a.bin";
    spec.torrent.trackers = {"https://tracker.test/a"};
    EXPECT_FALSE(validateSpec(spec).empty());
}
TEST(TorrentManagement, EitherSeedThresholdUsesSelectedPayloadAndActiveTimeWithoutOverflow) {
    TorrentOptions policy;
    EXPECT_TRUE(torrentSeedLimitReached(policy, 100, 0, 0));
    policy.seedAfterDownload = true;
    EXPECT_FALSE(torrentSeedLimitReached(policy, 100, 1000000, 1000000));
    policy.seedRatioPermille = 1500;
    EXPECT_FALSE(torrentSeedLimitReached(policy, 100, 149, 0));
    EXPECT_TRUE(torrentSeedLimitReached(policy, 100, 150, 0));
    EXPECT_FALSE(torrentSeedLimitReached(policy, 0, 150, 0));
    EXPECT_FALSE(torrentSeedLimitReached(policy, std::numeric_limits<std::int64_t>::max(),
                                         std::numeric_limits<std::int64_t>::max(), 0));
    policy.seedRatioPermille = 1000;
    EXPECT_FALSE(torrentSeedLimitReached(policy, 9223372036854775806LL, 9223372036854775805LL, 0));
    EXPECT_TRUE(torrentSeedLimitReached(policy, 9223372036854775806LL, 9223372036854775806LL, 0));
    policy.seedRatioPermille = 500;
    EXPECT_FALSE(torrentSeedLimitReached(policy, 9223372036854775807LL, 4611686018427387903LL, 0));
    EXPECT_TRUE(torrentSeedLimitReached(policy, 9223372036854775807LL, 4611686018427387904LL, 0));
    policy.seedRatioPermille = 1500;
    policy.seedSeconds = 3;
    EXPECT_FALSE(torrentSeedLimitReached(policy, 100, 0, 2999));
    EXPECT_TRUE(torrentSeedLimitReached(policy, 100, 0, 3000));
    EXPECT_TRUE(torrentSeedLimitReached(policy, 100, 150, 0));
}
