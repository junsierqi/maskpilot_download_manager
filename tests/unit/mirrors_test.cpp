#include "../../src/infrastructure/src/metalink/metalink_document.h"
#include "../../src/ui/src/models/task_list_codec.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <fstream>
#include <gtest/gtest.h>
#include <maskpilot/infrastructure/adapters.h>

using namespace maskpilot;
namespace {
DownloadSpec mirrored() {
    DownloadSpec spec;
    spec.url = "https://example.test/a";
    spec.destination = "verified.bin";
    spec.expectedSha256 = std::string(64, 'a');
    spec.mirrors = {{"https://mirror.test/b"}, 42};
    return spec;
}
std::string document(const std::string& body) {
    return "<metalink xmlns='urn:ietf:params:xml:ns:metalink'>" + body + "</metalink>";
}
std::string file(const std::string& name, const std::string& sources) {
    return "<file name='" + name + "'><size>42</size><hash type='sha-256'>" + std::string(64, 'a') +
           "</hash>" + sources + "</file>";
}
} // namespace
TEST(Mirrors, BoundedCodecAndTaskListRoundTripRetainIdentity) {
    auto spec = mirrored();
    EXPECT_TRUE(validateSpec(spec).empty());
    EXPECT_EQ(decodeMirrors(encodeMirrors(spec.mirrors)), spec.mirrors);
    Task task;
    task.id = newTaskId();
    task.spec = spec;
    const auto imported =
        ui::decodeTaskList(ui::encodeTaskList({task}), [](const auto&) { return DownloadSpec{}; });
    ASSERT_EQ(imported.downloads.size(), 1u);
    EXPECT_EQ(imported.downloads[0].mirrors, spec.mirrors);
    EXPECT_EQ(imported.downloads[0].expectedSha256, spec.expectedSha256);
    auto json = QJsonDocument::fromJson(ui::encodeTaskList({task})).object();
    json.insert("version", 1);
    EXPECT_THROW(ui::decodeTaskList(QJsonDocument(json).toJson(), [](const auto&) { return DownloadSpec{}; }),
                 std::invalid_argument);
    task.originAuthenticationRequired = true;
    EXPECT_THROW(ui::encodeTaskList({task}), std::invalid_argument);
    for (const auto& invalid : {std::string("-2\nhttps://a.test/a"), std::string("1x\n"),
                                std::string("42\nftp://a.test/a"), std::string(131073, 'x')})
        EXPECT_THROW(decodeMirrors(invalid), std::invalid_argument);
}
TEST(Mirrors, RefusesUnverifiedCredentialsPostAndDowngrade) {
    const auto original = mirrored();
    auto spec = original;
    spec.expectedSha256.clear();
    EXPECT_FALSE(validateSpec(spec).empty());
    for (int variant = 0; variant < 8; ++variant) {
        spec = original;
        switch (variant) {
        case 0:
            spec.cookie = "private=value";
            break;
        case 1:
            spec.authorization = "Bearer private";
            break;
        case 2:
            spec.headers = {{"X-Private", "value"}};
            break;
        case 3:
            spec.referrer = "https://private.test/";
            break;
        case 4:
            spec.httpRequest.method = HttpMethod::Post;
            break;
        case 5:
            spec.mirrors.urls = {"http://mirror.test/b"};
            break;
        case 6:
            spec.mirrors.urls = {spec.url};
            break;
        case 7:
            spec.mirrors.urls.resize(17, "https://mirror.test/b");
            break;
        }
        EXPECT_FALSE(validateSpec(spec).empty()) << variant;
    }
}
TEST(Mirrors, PauseCancelAndExhaustedBudgetStopBeforeNetwork) {
    struct Exhausted final : INativePayloadBudget {
        std::size_t accept(std::size_t) noexcept override { return 0; }
        void finish() noexcept override {}
        bool exhausted() const noexcept override { return true; }
        bool failed() const noexcept override { return false; }
    };
    QTemporaryDir temporary;
    ASSERT_TRUE(temporary.isValid());
    const auto root = std::filesystem::canonical(std::filesystem::path(temporary.path().toStdU16String()));
    Task task;
    task.id = newTaskId();
    task.spec = mirrored();
    task.spec.destination = root / "final.bin";
    for (int variant = 0; variant < 3; ++variant) {
        TransferControl control;
        control.pause = variant == 0;
        control.cancel = variant == 1;
        if (variant == 2)
            control.payloadBudget = std::make_shared<Exhausted>();
        int events = 0;
        makeMirrorTransfer()->run(task, root / "cache", control, [&](const TransferEvent& event) {
            ++events;
            EXPECT_EQ(event.outcome, variant == 1 ? TransferOutcome::Cancelled : TransferOutcome::Paused);
            EXPECT_FALSE(event.alternativeSourceAllowed);
        });
        EXPECT_EQ(events, 1);
        EXPECT_FALSE(std::filesystem::exists(root / "cache"));
    }
}
TEST(Mirrors, DirectAdapterRefusesExistingDestinationWithoutTouchingCaches) {
    QTemporaryDir temporary;
    ASSERT_TRUE(temporary.isValid());
    const auto root = std::filesystem::canonical(std::filesystem::path(temporary.path().toStdU16String()));
    Task task;
    task.id = newTaskId();
    task.spec = mirrored();
    task.spec.destination = root / "final.bin";
    std::ofstream(task.spec.destination) << "preserve";
    TransferControl control;
    int events = 0;
    makeMirrorTransfer()->run(task, root / "cache", control, [&](const TransferEvent& event) {
        ++events;
        EXPECT_EQ(event.outcome, TransferOutcome::Attention);
        EXPECT_FALSE(event.alternativeSourceAllowed);
    });
    EXPECT_EQ(events, 1);
    EXPECT_FALSE(std::filesystem::exists(root / "cache"));
    EXPECT_EQ(std::filesystem::file_size(task.spec.destination), 8u);
}
TEST(Metalink, V4PrioritiesRelativeBasesAndHttpsPreference) {
    QTemporaryDir temporary;
    ASSERT_TRUE(temporary.isValid());
    MetalinkInspectionRequest request;
    request.directory =
        std::filesystem::canonical(std::filesystem::path(temporary.path().toStdU16String())) / "output";
    request.defaults.cookie = "manifest=private";
    auto files =
        metalink::parse(document(file("nested/file.bin",
                                      "<url priority='1'>http://insecure.test/a</url>"
                                      "<url priority='3' xml:base='https://mirror.test/base/'>part.bin</url>"
                                      "<url priority='2'>https://first.test/a</url>")),
                        "https://manifest.test/index.meta4", request);
    ASSERT_EQ(files.size(), 1u);
    EXPECT_EQ(files[0].url, "https://first.test/a");
    EXPECT_EQ(files[0].mirrors.urls, std::vector<std::string>{"https://mirror.test/base/part.bin"});
    EXPECT_EQ(files[0].mirrors.expectedBytes, 42);
    EXPECT_TRUE(files[0].startPaused);
    EXPECT_TRUE(files[0].cookie.empty());
    EXPECT_FALSE(std::filesystem::exists(request.directory));
}
TEST(Metalink, LegacyAndRefusalAreSideEffectFree) {
    QTemporaryDir temporary;
    ASSERT_TRUE(temporary.isValid());
    const auto root = std::filesystem::canonical(std::filesystem::path(temporary.path().toStdU16String()));
    MetalinkInspectionRequest request;
    request.directory = root / "output";
    const auto hash = "<hash type='sha256'>" + std::string(64, 'a') + "</hash>";
    const auto legacy =
        "<metalink xmlns='http://www.metalinker.org/' version='3.0'><files><file name='a.bin'>"
        "<verification>" +
        hash +
        "</verification><resources><url preference='20'>https://last.test/a</url>"
        "<url preference='90'>https://first.test/a</url></resources></file></files></metalink>";
    const auto files = metalink::parse(legacy, {}, request);
    ASSERT_EQ(files.size(), 1u);
    EXPECT_EQ(files[0].url, "https://first.test/a");
    for (const auto& invalid :
         {document(file("../outside", "<url>https://a.test/a</url>")),
          document(file("CON.txt", "<url>https://a.test/a</url>")),
          document(file("A", "<url>https://a.test/a</url>") + file("a/child", "<url>https://a.test/a</url>")),
          document("<file name='a'><url>https://a.test/a</url></file>"),
          document(file("a", "<url>https://user:secret@a.test/a</url>")),
          document(file("a", "<url priority='0'>https://a.test/a</url>")),
          std::string("<!DOCTYPE metalink [<!ENTITY value SYSTEM 'file:///private'>]>") +
              document("&value;")})
        EXPECT_THROW(metalink::parse(invalid, {}, request), std::invalid_argument);
    EXPECT_FALSE(std::filesystem::exists(request.directory));
    std::filesystem::create_directory(request.directory);
    std::ofstream(request.directory / "a") << "preserve";
    EXPECT_THROW(metalink::parse(document(file("a", "<url>https://a.test/a</url>")), {}, request),
                 std::invalid_argument);
    EXPECT_EQ(std::filesystem::file_size(request.directory / "a"), 8u);
#ifndef _WIN32
    std::filesystem::create_directory_symlink(request.directory, root / "linked");
    request.directory = root / "linked" / "child";
    EXPECT_THROW(metalink::parse(document(file("b", "<url>https://a.test/a</url>")), {}, request),
                 std::invalid_argument);
#endif
}
TEST(Metalink, BoundsFilesSourcesDepthNodesAndDocumentBytesBeforeAnyOutput) {
    QTemporaryDir temporary;
    ASSERT_TRUE(temporary.isValid());
    MetalinkInspectionRequest request;
    request.directory =
        std::filesystem::canonical(std::filesystem::path(temporary.path().toStdU16String())) / "output";
    std::string manyFiles, manySources, deep, wide;
    for (int index = 0; index < 1001; ++index)
        manyFiles += file(std::to_string(index), "<url>https://source.test/a</url>");
    for (int index = 0; index < 18; ++index)
        manySources += "<url>https://source.test/" + std::to_string(index) + "</url>";
    for (int index = 0; index < 70; ++index)
        deep += "<x>";
    for (int index = 0; index < 70; ++index)
        deep += "</x>";
    for (int index = 0; index < 20001; ++index)
        wide += "<x/>";
    std::string utf16 = "\xff\xfe";
    for (const auto character : document("<!DOCTYPE forbidden>")) {
        utf16 += character;
        utf16 += '\0';
    }
    for (const auto& invalid : {document(manyFiles), document(file("a", manySources)), document(deep),
                                document(wide), utf16, std::string(maxMetalinkBytes + 1, 'x')})
        EXPECT_THROW(metalink::parse(invalid, {}, request), std::invalid_argument);
    EXPECT_FALSE(std::filesystem::exists(request.directory));
}
