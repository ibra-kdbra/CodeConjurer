#include "app/prompt.hpp"

#include <gtest/gtest.h>

#include <stdexcept>

using namespace cgen;

namespace {

const std::vector<MenuEntry> languages = {{"C", ""}, {"C++", ""}};
const std::vector<MenuEntry> standards = {{"C11", "", "11"}, {"C17", "", "17"}, {"C23", "", "23"}};

int choose(const std::vector<MenuEntry>& entries, const std::string& answer) {
    try {
        return static_cast<int>(choose_entry(entries, answer));
    } catch (const std::invalid_argument&) {
        return -1;
    }
}

}  // namespace

TEST(Menu, NumberTextAndBeginning) {
    EXPECT_EQ(choose(languages, "1"), 0);
    EXPECT_EQ(choose(languages, "2"), 1);
    EXPECT_EQ(choose(languages, "c++"), 1);
    EXPECT_EQ(choose(languages, "C++"), 1);
    EXPECT_EQ(choose(languages, "c+"), 1);
    EXPECT_EQ(choose(languages, "c"), 0);  // the complete text wins over the beginning of C++
    EXPECT_EQ(choose(standards, "17"), 1);
    EXPECT_EQ(choose(standards, "c2"), 2);
    EXPECT_EQ(choose(standards, "3"), 2);
}

TEST(Menu, Refused) {
    for (const char* answer : {"", "0", "3", "+2", "02", "2 1", "2x", "*", "-1", "99999999999999999999", "c++ ", "d", "1."}) {
        EXPECT_EQ(choose(languages, answer), -1) << answer;
    }
    EXPECT_EQ(choose(standards, "c"), -1);  // fits to several entries
    EXPECT_EQ(choose(standards, "c1"), -1);
}
