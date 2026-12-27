#include "filelock/names.hpp"
#include "support.hpp"

namespace filelock::test {
namespace {

using namespace std::string_view_literals;

TEST(OfferedName, HostileNamesAreRefused)
{
    for (const std::string_view name :
         {""sv, "."sv, ".."sv, "../x"sv, "/etc/x"sv, "a/b"sv, "a\\b"sv, ".bashrc"sv, "-rf"sv, "a\nb"sv, "\x1b[2J"sv,
          "a\x7f"sv, "a\0b"sv, "tab\t"sv})
        EXPECT_NE(offeredNameProblem(name), std::nullopt) << printable(name);
    EXPECT_NE(offeredNameProblem(std::string(256, 'a')), std::nullopt);
}

TEST(OfferedName, OrdinaryNamesAreAccepted)
{
    for (const std::string_view name :
         {"a"sv, "report.pdf"sv, "with space.txt"sv, "a-b"sv, "a..b"sv, "x."sv, "Z\xc3\xbcrich.txt"sv, "~"sv, "$HOME"sv})
        EXPECT_EQ(offeredNameProblem(name), std::nullopt) << name;
    EXPECT_EQ(offeredNameProblem(std::string(255, 'a')), std::nullopt);
}

TEST(ComponentName, LocalUserMayChooseMore)
{
    EXPECT_EQ(componentProblem(".bashrc"), std::nullopt);
    EXPECT_EQ(componentProblem("-rf"), std::nullopt);
    for (const std::string_view name : {""sv, "."sv, ".."sv, "a/b"sv, "/a"sv, "a/"sv, "a\0b"sv})
        EXPECT_NE(componentProblem(name), std::nullopt) << printable(name);
    EXPECT_NE(componentProblem(std::string(256, 'a')), std::nullopt);
}

TEST(Printable, NothingReachesTheTerminalAsAControl)
{
    EXPECT_EQ(printable("plain text.txt"), "plain text.txt");
    EXPECT_EQ(printable("Z\xc3\xbcrich \xe2\x82\xac \xf0\x9f\x8c\xb2"), "Z\xc3\xbcrich \xe2\x82\xac \xf0\x9f\x8c\xb2");
    EXPECT_EQ(printable("\x1b[2J\n\r\x7f"), "\\x1b[2J\\x0a\\x0d\\x7f");
    EXPECT_EQ(printable("back\\slash"), "back\\\\slash");
    EXPECT_EQ(printable("a\0b"sv), "a\\x00b");
    EXPECT_EQ(printable("\xc2\x9b""2J"), "\\xc2\\x9b2J") << "an 8-bit control sequence";
    EXPECT_EQ(printable("a\xe2\x80\xae""fdp.exe"), "a\\xe2\\x80\\xaefdp.exe") << "text direction override";
}

TEST(Printable, InvalidUtf8IsShownByteByByte)
{
    EXPECT_EQ(printable("\xff"), "\\xff");
    EXPECT_EQ(printable("\xc3"), "\\xc3");             // cut off
    EXPECT_EQ(printable("\xc0\xaf"), "\\xc0\\xaf");    // too long for a slash
    EXPECT_EQ(printable("\xe0\x80\xaf"), "\\xe0\\x80\\xaf");
    EXPECT_EQ(printable("\xed\xa0\x80"), "\\xed\\xa0\\x80"); // half of a surrogate pair
    EXPECT_EQ(printable("\xf4\x90\x80\x80"), "\\xf4\\x90\\x80\\x80");
    EXPECT_EQ(printable("\xe2\x82""A"), "\\xe2\\x82A");
}

TEST(SplitPath, Cases)
{
    const struct {
        const char* path;
        const char* directory;
        const char* name;
    } cases[] = {{"a", ".", "a"},       {"./a", ".", "a"},     {"/a", "/", "a"},  {"d/a", "d", "a"},
                 {"/x/y/a", "/x/y", "a"}, {"d/", "d", ""},       {"d//a", "d/", "a"}, {"", ".", ""}};
    for (const auto& c : cases) {
        EXPECT_EQ(splitPath(c.path).directory, c.directory) << c.path;
        EXPECT_EQ(splitPath(c.path).name, c.name) << c.path;
    }
}

} // namespace
} // namespace filelock::test
