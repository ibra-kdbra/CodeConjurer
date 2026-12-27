#include "term/terminal_type.hpp"

#include <gtest/gtest.h>
#include <stdlib.h>

#include <filesystem>
#include <fstream>

namespace {

namespace fs = std::filesystem;
using term::ColorDepth;
using term::examine_terminal;

class TerminalType : public ::testing::Test {
protected:
    void SetUp() override {
        std::string pattern = (fs::temp_directory_path() / "terminal-type-XXXXXX").string();
        ASSERT_NE(mkdtemp(pattern.data()), nullptr);
        directory_ = pattern;
    }
    void TearDown() override { fs::remove_all(directory_); }

    static std::string number(int value, bool wide) {
        std::string bytes;
        for (int index = 0; index < (wide ? 4 : 2); ++index) bytes += static_cast<char>(value >> (8 * index));
        return bytes;
    }
    // An entry in the format of term(5) with an odd length of the names, so that the padding is tested.
    void add_entry(const std::string& name, int colors, bool wide, const std::string& strings) {
        std::string names = name + "|a terminal";
        if (names.size() % 2 == 0) names += "s";
        names += '\0';
        const int flags = 3;
        std::string content = number(wide ? 01036 : 0432, false) + number(static_cast<int>(names.size()), false) +
                              number(flags, false) + number(14, false) + number(0, false) + number(0, false);
        content += names + std::string(flags, '\0');
        if (content.size() % 2 != 0) content += '\0';
        for (int index = 0; index < 14; ++index) content += number(index == 13 ? colors : -1, wide);
        write(name, content + strings);
    }
    void write(const std::string& name, const std::string& content) {
        fs::create_directories(directory_ + "/" + name.substr(0, 1));
        std::ofstream(directory_ + "/" + name.substr(0, 1) + "/" + name, std::ios::binary) << content;
    }
    term::TerminalType examine(const std::string& name) { return examine_terminal(name, {directory_}); }

    std::string directory_;
    const std::string placing_ = "\x1b[%i%p1%d;%p2%dH";
};

TEST_F(TerminalType, ReadsTheNumberOfColours) {
    add_entry("none", -1, false, placing_);
    add_entry("eight", 8, false, placing_);
    add_entry("many", 256, true, placing_);
    add_entry("direct", 0x1000000, true, placing_);
    EXPECT_TRUE(examine("none").usable);
    EXPECT_EQ(examine("none").colors, ColorDepth::none);
    EXPECT_EQ(examine("eight").colors, ColorDepth::basic);
    EXPECT_EQ(examine("many").colors, ColorDepth::extended);
    EXPECT_EQ(examine("direct").colors, ColorDepth::extended);
}

TEST_F(TerminalType, RefusesWhatCannotWork) {
    add_entry("printer", -1, false, "\f");
    write("empty", "");
    for (const std::string name : {"", "printer", "no-such-terminal", "../../etc/passwd", "empty"}) {
        const auto type = examine(name);
        EXPECT_FALSE(type.usable) << name;
        EXPECT_FALSE(type.problem.empty()) << name;
    }
}

TEST_F(TerminalType, KnowsUsualNamesWithoutADatabase) {
    EXPECT_EQ(examine("xterm").colors, ColorDepth::basic);
    EXPECT_EQ(examine("tmux-256color").colors, ColorDepth::extended);
    EXPECT_TRUE(examine("vt100").usable);
    EXPECT_EQ(examine("vt100").colors, ColorDepth::none);
    EXPECT_FALSE(examine("dumb").usable);
}

TEST_F(TerminalType, DamagedEntriesAreHarmless) {
    add_entry("good", 8, true, placing_);
    std::string content;
    {
        std::ifstream file(directory_ + "/g/good", std::ios::binary);
        content.assign(std::istreambuf_iterator<char>(file), {});
    }
    for (std::size_t length = 0; length < content.size(); ++length) {
        write("cut", content.substr(0, length));
        examine("cut");
        std::string changed = content;
        changed[length] = '\xFF';
        write("bad", changed);
        examine("bad");
    }
}

}  // namespace
