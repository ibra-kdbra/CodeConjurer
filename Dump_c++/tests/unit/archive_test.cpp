#include "archive.h"

#include <gtest/gtest.h>

#include "errors.h"

namespace abidump {
namespace {

std::string field(const std::string& text, std::size_t width) { return text + std::string(width - text.size(), ' '); }

std::string member(const std::string& name, const std::string& content, const std::string& size = "") {
    std::string text = field(name, 16) + field("0", 12) + field("0", 6) + field("0", 6) + field("644", 8) +
                       field(size.empty() ? std::to_string(content.size()) : size, 10) + "`\n" + content;
    if (text.size() % 2 != 0) text += '\n';
    return text;
}

const std::string magic = "!<arch>\n";

ByteView view(const std::string& text) { return {reinterpret_cast<const unsigned char*>(text.data()), text.size()}; }

/// `name=content` of each member, separated by spaces.
std::string read(const std::string& archive) {
    std::string all;
    for (const ArchiveMember& m : read_archive(view(archive))) {
        all += (all.empty() ? "" : " ") + m.name + "=" + std::string(m.bytes.as_text());
    }
    return all;
}

std::string error_of(const std::string& archive) {
    try {
        read(archive);
    } catch (const DamagedFile& error) {
        return error.what();
    }
    return "";
}

TEST(Archive, FormOfGnu) {
    const std::string archive = magic + member("/", "index") + member("//", "a_very_long_name_of_a_file.o/\nanother_long_name.o/\n") +
                                member("short.o/", "abc") + member("/0", "x") + member("/30", "yz") + member("with space.o/", "");
    EXPECT_TRUE(is_archive(view(archive)));
    EXPECT_EQ(read(archive), "short.o=abc a_very_long_name_of_a_file.o=x another_long_name.o=yz with space.o=");
}

TEST(Archive, FormOfBsd) {
    const std::string archive = magic + member("#1/20", std::string("__.SYMDEF SORTED\0\0\0\0", 20) + "index") + member("short.o", "abc") +
                                member("#1/12", std::string("long name.o\0", 12) + "content");
    EXPECT_EQ(read(archive), "short.o=abc long name.o=content");
}

TEST(Archive, Empty) { EXPECT_TRUE(read_archive(view(magic)).empty()); }

TEST(Archive, OtherFiles) {
    EXPECT_FALSE(is_archive(view("")));
    EXPECT_FALSE(is_archive(view("!<arch>")));
    EXPECT_FALSE(is_archive(view("\x7f" "ELF")));
    EXPECT_TRUE(is_archive(view("!<thin>\n")));
    EXPECT_THROW(read_archive(view("!<thin>\n")), UnsupportedFile);
}

TEST(Archive, DamagedHeaders) {
    const std::string good = magic + member("a.o/", "abc");
    EXPECT_EQ(error_of(good.substr(0, 40)), "the archive ends inside the header at 0x8");
    EXPECT_EQ(error_of(magic + member("a.o/", "abc", "4")), "");
    EXPECT_EQ(error_of(magic + member("a.o/", "abc", "5")), "the archive member at 0x8 ends at 0x49, but the file has only 0x48 bytes");
    EXPECT_EQ(error_of(magic + member("a.o/", "abc", "9999999999")).substr(0, 25), "the archive member at 0x8");
    EXPECT_EQ(error_of(magic + member("a.o/", "abc", "x")), "there is no valid header of an archive member at 0x8");
    EXPECT_EQ(error_of(magic + member("a.o/", "abc", "-3")), "there is no valid header of an archive member at 0x8");
    EXPECT_EQ(error_of(magic + member("/7", "abc")), "the archive member at 0x8 has no valid name");
    EXPECT_EQ(error_of(magic + member("#1/7", "abc")), "the archive member at 0x8 has no valid name");
    std::string broken = good;
    broken[8 + 58] = 'x';
    EXPECT_EQ(error_of(broken), "there is no valid header of an archive member at 0x8");
}

TEST(Archive, CutOffAnywhere) {
    const std::string archive = magic + member("/", "index") + member("//", "a_long_name_of_a_file.o/\n") + member("/0", "x") + member("b.o/", "content");
    for (std::size_t length = 0; length < archive.size(); ++length) {
        const std::string part = archive.substr(0, length);
        if (!is_archive(view(part))) continue;
        try {
            EXPECT_LE(read_archive(view(part)).size(), 2u);
        } catch (const DamagedFile&) {
        }
    }
}

}  // namespace
}  // namespace abidump
