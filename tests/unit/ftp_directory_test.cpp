#include <filesystem>
#include <gtest/gtest.h>
#include <maskpilot/application/ftp_directory.h>

using namespace maskpilot;
TEST(FtpDirectory, ParsesMachineFactsAndKeepsExactNames) {
    const auto entries =
        parseFtpDirectoryListing("type=cdir; .\r\ntype=pdir; ..\r\nTyPe=dir; sub\r\n"
                                 "type=file;size=0; empty.bin\r\ntype=file;size=12; 中文 file.bin\r\n");
    ASSERT_EQ(entries.size(), 3);
    EXPECT_EQ(entries[0].name, "empty.bin");
    EXPECT_EQ(entries[0].size, 0);
    EXPECT_EQ(entries[1].name, "sub");
    EXPECT_TRUE(entries[1].directory);
    EXPECT_EQ(entries[2].name, "中文 file.bin");
    EXPECT_EQ(entries[2].size, 12);
}
TEST(FtpDirectory, RejectsUnsafeAmbiguousAndUnboundedListings) {
    for (const auto* listing :
         {"type=file;size=1; ../outside\r\n", "type=file;size=1; a/b\r\n", "type=file;size=1; a\\b\r\n",
          "type=file;size=1; CON.txt\r\n", "type=file;size=1; .maskpilot-state\r\n",
          "type=OS.unix=slink; target\r\n", "type=file; file\r\n", "type=file;size=-1; file\r\n",
          "type=file;size=9223372036854775808; file\r\n", "type=file;size=1;size=2; file\r\n",
          "type=file;type=dir;size=1; file\r\n", "type=file;size=1; A\r\ntype=file;size=1; a\r\n",
          "-rw-r--r-- 1 user group 1 Dec 1 file\r\n"})
        EXPECT_THROW(parseFtpDirectoryListing(listing), std::invalid_argument) << listing;
    EXPECT_THROW(parseFtpDirectoryListing(std::string(maxFtpDirectoryListingBytes + 1, 'x')),
                 std::invalid_argument);
    EXPECT_THROW(parseFtpDirectoryListing("type=file;size=1; \xc0\xaf\r\n"), std::invalid_argument);
}
TEST(FtpDirectory, RejectsIncompatibleRequestsBeforeNetwork) {
    DownloadSpec spec;
    spec.url = "ftp://example.invalid/tree/";
    spec.destination = std::filesystem::temp_directory_path() / newTaskId();
    EXPECT_NO_THROW(validateFtpDirectoryRequest(spec));
    EXPECT_FALSE(std::filesystem::exists(spec.destination));
    for (const auto* url : {"https://example.invalid/", "ftp://example.invalid/tree/?query",
                            "ftp://example.invalid/tree/#fragment", "ftp://user:pass@example.invalid/"}) {
        auto candidate = spec;
        candidate.url = url;
        EXPECT_THROW(validateFtpDirectoryRequest(candidate), std::invalid_argument);
    }
    spec.expectedSha256 = std::string(64, 'a');
    EXPECT_THROW(validateFtpDirectoryRequest(spec), std::invalid_argument);
}
