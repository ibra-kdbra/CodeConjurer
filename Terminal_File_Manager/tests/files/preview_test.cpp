// The preview: only the beginning is read, and nothing that could block is opened.
#include <gtest/gtest.h>
#include <sys/resource.h>
#include <unistd.h>

#include <chrono>
#include <random>

#include "files/preview.hpp"
#include "support/sandbox.hpp"
#include "support/special_os.hpp"

namespace {

using files::Preview;
using test::Sandbox;

Preview preview_of(files::Os& os, const Sandbox& sandbox, const std::string& name, bool hidden = true) {
    files::Os real;
    files::PreviewRequest request;
    request.directory = sandbox.place().handle;
    request.entry = files::examine(real, request.directory->get(), name);
    request.show_hidden = hidden;
    return files::load_preview(os, request);
}

TEST(PreviewOf, TextWithEveryKindOfLineEnd) {
    const Sandbox sandbox;
    files::Os os;
    sandbox.file("a", "one\ntwo\r\n\nlast");
    const Preview preview = preview_of(os, sandbox, "a");
    EXPECT_EQ(preview.kind, Preview::Kind::text);
    EXPECT_EQ(preview.lines, (std::vector<std::string>{"one", "two", "", "last"}));
    EXPECT_TRUE(preview.complete);
    sandbox.file("empty", "");
    EXPECT_EQ(preview_of(os, sandbox, "empty").kind, Preview::Kind::text);
    EXPECT_TRUE(preview_of(os, sandbox, "empty").lines.empty());
}

TEST(PreviewOf, TextOrNot) {
    EXPECT_FALSE(files::looks_binary("text\twith\x1b[1m colours and ü\n", true));
    EXPECT_TRUE(files::looks_binary(std::string("a\0b", 3), true));
    EXPECT_FALSE(files::looks_binary("caf\xe9 in an old encoding\n", true)) << "invalid UTF-8 alone is not enough";
    EXPECT_FALSE(files::looks_binary("\x01 alone", true));
    EXPECT_TRUE(files::looks_binary("\x01\xe9", true));
    EXPECT_FALSE(files::looks_binary("\x01 cut \xc3", false)) << "the rest of the letter may follow";
    EXPECT_TRUE(files::looks_binary("\x01 cut \xc3", true));
    EXPECT_FALSE(files::looks_binary("", true));
}

TEST(PreviewOf, DirectoriesInTheChosenOrder) {
    const Sandbox sandbox;
    files::Os os;
    sandbox.directory("d");
    sandbox.file("d/b10");
    sandbox.file("d/b9");
    sandbox.directory("d/.hidden");
    Preview preview = preview_of(os, sandbox, "d");
    ASSERT_EQ(preview.entries.size(), 3U);
    EXPECT_EQ(preview.entries[0].name, "b9");
    EXPECT_EQ(preview.entries[2].name, ".hidden");
    EXPECT_EQ(preview_of(os, sandbox, "d", false).entry_count, 2U);
    for (int index = 0; index < 1000; ++index) sandbox.file("d/x" + std::to_string(index), "");
    preview = preview_of(os, sandbox, "d");
    EXPECT_EQ(preview.entry_count, 1003U);
    EXPECT_EQ(preview.entries.size(), files::preview_lines);
    EXPECT_EQ(preview.entries[2].name, "x0");
}

TEST(PreviewOf, LinksShowTheirTargetAndWhatIsBehind) {
    const Sandbox sandbox;
    files::Os os;
    sandbox.file("a", "text\n");
    sandbox.link("link", "a");
    sandbox.link("broken", "nowhere");
    EXPECT_EQ(preview_of(os, sandbox, "link").link_target, "a");
    EXPECT_EQ(preview_of(os, sandbox, "link").lines, std::vector<std::string>{"text"});
    EXPECT_EQ(preview_of(os, sandbox, "broken").kind, Preview::Kind::problem);
    EXPECT_EQ(preview_of(os, sandbox, "broken").link_target, "nowhere");
    EXPECT_EQ(preview_of(os, sandbox, "broken").text, "the target is missing");
    sandbox.link("loop", "loop");
    EXPECT_EQ(preview_of(os, sandbox, "loop").kind, Preview::Kind::problem);
    EXPECT_EQ(preview_of(os, sandbox, "loop").text, "target: Too many levels of symbolic links");
}

TEST(PreviewOf, PipesSocketsAndDevicesAreNeverOpened) {
    const Sandbox sandbox;
    test::SpecialOs os;
    sandbox.pipe("pipe");
    sandbox.socket("socket");
    sandbox.link("to-pipe", "pipe");
    sandbox.link("null", "/dev/null");
    for (const char* name : {"pipe", "socket", "to-pipe", "null"}) {
        EXPECT_EQ(preview_of(os, sandbox, name).kind, Preview::Kind::special) << name;
    }
    EXPECT_EQ(os.calls, 0);
}

TEST(PreviewOf, AFileThatHasBecomeAPipeDoesNotBlock) {
    const Sandbox sandbox;
    files::Os os;
    sandbox.file("a");
    files::PreviewRequest request;
    request.directory = sandbox.place().handle;
    request.entry = files::examine(os, request.directory->get(), "a");
    sandbox.remove("a");
    sandbox.pipe("a");
    EXPECT_EQ(files::load_preview(os, request).kind, Preview::Kind::problem);
    sandbox.remove("a");
    EXPECT_EQ(files::load_preview(os, request).text, "No such file or directory");
}

TEST(PreviewOf, AHugeFileCostsNothing) {
    const Sandbox sandbox;
    const files::Handle file(open(sandbox.path("huge").c_str(), O_CREAT | O_RDWR, 0600));
    ASSERT_EQ(write(file.get(), "beginning\n", 10), 10);
    if (ftruncate(file.get(), 100LL << 30) != 0) GTEST_SKIP() << "no files of this size here";
    test::SpecialOs os;
    const auto begin = std::chrono::steady_clock::now();
    const Preview preview = preview_of(os, sandbox, "huge");
    EXPECT_LT(std::chrono::steady_clock::now() - begin, std::chrono::milliseconds(50));
    EXPECT_EQ(preview.size, 100ULL << 30);
    EXPECT_FALSE(preview.complete);
    EXPECT_LT(os.calls, 10);
}

TEST(PreviewOf, AThousandDamagedFiles) {
    const Sandbox sandbox;
    files::Os os;
    std::mt19937 random(2024);
    for (int round = 0; round < 1000; ++round) {
        std::string content(random() % 9000, '\0');
        const unsigned kind = random() % 4;
        for (char& byte : content) {
            const unsigned value = random();
            byte = static_cast<char>(kind == 0 ? value : kind == 1 ? value % 32 : kind == 2 ? 0xC0 + value % 64 : 32 + value % 96);
        }
        sandbox.file("file", content);
        const Preview preview = preview_of(os, sandbox, "file");
        ASSERT_TRUE(preview.kind == Preview::Kind::text || preview.kind == Preview::Kind::binary);
        ASSERT_LE(preview.lines.size(), files::preview_lines);
        for (const std::string& line : preview.lines) ASSERT_EQ(line.find('\n'), std::string::npos);
    }
}

}  // namespace
