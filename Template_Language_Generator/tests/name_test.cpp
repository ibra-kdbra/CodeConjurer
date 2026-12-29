#include "core/name.hpp"

#include <gtest/gtest.h>

#include "core/errors.hpp"
#include "core/text.hpp"

using namespace cgen;

namespace {

struct NameRow {
    const char* typed;
    const char* file_name;
    const char* library_file;
    const char* identifier;
};

std::string refusal(const std::string& name) {
    try {
        make_project_name(name);
    } catch (const UsageError& error) {
        return error.what();
    }
    return "";
}

}  // namespace

TEST(Name, Forms) {
    for (const NameRow& row : {
             NameRow{"demo", "demo", "libdemo", "demo"},
             NameRow{"Weather Station", "Weather-Station", "libWeather-Station", "weather_station"},
             NameRow{"MyLib", "MyLib", "libMyLib", "mylib"},
             NameRow{"libfoo", "libfoo", "libfoo", "libfoo"},
             NameRow{"json-2.0", "json-2.0", "libjson-2.0", "json_2_0"},
             NameRow{"a--b", "a--b", "liba--b", "a_b"},
             NameRow{"a - _b", "a---_b", "liba---_b", "a_b"},
             NameRow{"new", "new", "libnew", "new_"},
             NameRow{"Not", "Not", "libNot", "not_"},
             NameRow{"std", "std", "libstd", "std_"},
             NameRow{"test", "test", "libtest", "test"},
             NameRow{"all", "all", "liball", "all"},
             NameRow{"clean", "clean", "libclean", "clean"},
             NameRow{"install", "install", "libinstall", "install"},
             NameRow{"src", "src", "libsrc", "src"},
             NameRow{"lib", "lib", "liblib", "lib"},
         }) {
        const ProjectName name = make_project_name(row.typed);
        EXPECT_EQ(name.typed, row.typed);
        EXPECT_EQ(name.file_name, row.file_name);
        EXPECT_EQ(name.library_file, row.library_file);
        EXPECT_EQ(name.identifier, row.identifier);
        EXPECT_EQ(name.macro, to_upper(row.identifier));
        EXPECT_EQ("lib" + name.link_name, name.library_file);
    }
}

// Two underscores in one name are reserved in C++.
TEST(Name, PrefixesHaveOneUnderscore) {
    EXPECT_EQ(make_project_name("new").function_prefix, "new_");
    EXPECT_EQ(make_project_name("new").macro_prefix, "NEW_");
    EXPECT_EQ(make_project_name("a__b").function_prefix, "a_b_");
    EXPECT_EQ(make_project_name("a__b").macro_prefix, "A_B_");
}

TEST(Name, Refused) {
    for (const char* name : {"", "C#demo", "a$b", "a:b", "it's", "50%", "a/b", "../x", "-x", "Größe", ".x", "_x", "9a", " a",
                             "a ", "a.", "a-", "a_", "a\nb", "a\tb", "/", "."}) {
        EXPECT_NE(refusal(name), "") << name;
    }
}

TEST(Name, MessageNamesTheFirstWrongCharacter) {
    EXPECT_NE(refusal("ab$c#d").find("contains '$'"), std::string::npos) << refusal("ab$c#d");
    EXPECT_NE(refusal("Größe").find("contains 'ö'"), std::string::npos) << refusal("Größe");
    EXPECT_NE(refusal("a\x1b").find("contains '\\x1b'"), std::string::npos);
    EXPECT_NE(refusal("-x").find("begins with '-'"), std::string::npos);
    EXPECT_NE(refusal("a/b").find("--title"), std::string::npos);
}

TEST(Name, Length) {
    EXPECT_EQ(refusal(std::string(64, 'x')), "");
    EXPECT_NE(refusal(std::string(65, 'x')), "");
    EXPECT_NE(refusal(std::string(100000, 'x')), "");
}

TEST(Name, EveryByteInTheMiddle) {
    for (int c = 0; c < 256; ++c) {
        const char byte = static_cast<char>(c);
        const bool allowed = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' ||
                             c == '-' || c == '_' || c == '.';
        EXPECT_EQ(refusal(std::string("a") + byte + "b").empty(), allowed) << c;
    }
}

// "namespace clock {}" does not compile together with <ctime>.
TEST(Name, NamesOfTheSystemHeadersAreReserved) {
    for (const char* name : {"clock", "time", "signal", "log", "index", "write", "errno", "main", "linux", "while", "a64l",
                             "yn", "alignas", "xor_eq", "clog", "fdiv", "glob", "uname", "entry", "size_t", "fopen64",
                             "sinf32x", "strtof32_l", "getc_unlocked", "pthread_create"}) {
        EXPECT_EQ(make_project_name(name).identifier, std::string(name) + "_");
    }
    for (const char* name : {"tim", "clocks", "app", "json", "engine", "base64", "x64", "t", "md_l", "globe"}) {
        EXPECT_FALSE(is_reserved_identifier(name)) << name;
    }
}

TEST(Name, LibrariesOfTheSystem) {
    for (const char* name : {"c", "m", "libm", "dl", "pthread", "gcc_s", "tool.pc"}) {
        EXPECT_THROW(check_library_name(make_project_name(name)), UsageError) << name;
    }
    for (const char* name : {"C", "cc", "lib", "libmm", "pc"}) {
        EXPECT_NO_THROW(check_library_name(make_project_name(name))) << name;
    }
}
