#include "core/filters.hpp"

#include <gtest/gtest.h>

#include <random>

using namespace cgen;

namespace {

bool is_punctuation(char c) { return std::string("!\"#$%&'()*+,-./:;<=>?@[\\]^_`{|}~").find(c) != std::string::npos; }

// What a reader of CommonMark sees: a backslash before punctuation disappears.
std::string read_markdown(const std::string& text) {
    std::string result;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\\' && i + 1 < text.size() && is_punctuation(text[i + 1])) {
            ++i;
        }
        result += text[i];
    }
    return result;
}

std::string read_c_string(const std::string& text) {
    std::string result;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\\') {
            ++i;
        }
        result += text[i];
    }
    return result;
}

// The rules of GNU make for a value: $$, and backslashes before #.
std::string read_make(std::string text) {
    std::string result;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\\') {
            std::size_t end = i;
            while (end < text.size() && text[end] == '\\') {
                ++end;
            }
            const std::size_t count = end - i;
            if (end < text.size() && text[end] == '#') {
                EXPECT_EQ(count % 2, 1U) << "begins a comment: " << text;
                result += std::string(count / 2, '\\') + "#";
                i = end;
            } else {
                EXPECT_LT(end, text.size()) << "continues the line: " << text;
                result += std::string(count, '\\');
                i = end - 1;
            }
        } else if (text.compare(i, 2, "$$") == 0) {
            result += '$';
            ++i;
        } else if (text.compare(i, 3, "$()") == 0) {
            i += 2;
        } else {
            EXPECT_NE(text[i], '#') << "begins a comment: " << text;
            EXPECT_NE(text[i], '$') << text;
            result += text[i];
        }
    }
    return result;
}

std::string random_text(std::mt19937& random) {
    static const std::string characters = "\\\\\\##$$\"'*/?%`_[]()<>&{}|~!@;:=+-.1a B";
    std::string result(random() % 12, ' ');
    for (char& c : result) {
        c = characters[random() % characters.size()];
    }
    return result;
}

}  // namespace

TEST(Filters, Markdown) {
    EXPECT_EQ(markdown_text("C:\\data\\new"), "C:\\data\\new");
    EXPECT_EQ(markdown_text("100% \"free\" \\ */ $(HOME) #1 ${x} <b>"),
              "100% \"free\" \\ \\*/ \\$(HOME) \\#1 \\${x} \\<b>");
    EXPECT_EQ(markdown_text("snake_case _it_"), "snake_case \\_it\\_");
    EXPECT_EQ(markdown_text("1. first"), "1\\. first");
    EXPECT_EQ(markdown_text("- a - b"), "\\- a - b");
    EXPECT_EQ(markdown_text("a &amp; b & c"), "a \\&amp; b & c");
    EXPECT_EQ(markdown_text("costs $5"), "costs $5");
    EXPECT_EQ(markdown_text("end\\"), "end\\\\");
    EXPECT_EQ(markdown_text("C# and F #"), "C# and F \\#");
    EXPECT_EQ(markdown_text("R&D &c. &#38;"), "R&D &c. \\&#38;");
    EXPECT_EQ(markdown_text("a < b <3 <{a@b>"), "a < b \\<3 \\<{a@b>");
}

// GitHub makes links of web addresses, and a backslash would become a part of the link.
TEST(Filters, WebAddressesInMarkdown) {
    EXPECT_EQ(markdown_text("see https://example.org/my_page?a=1&b=2."), "see https://example.org/my_page?a=1&b=2.");
    EXPECT_EQ(markdown_text("see https://example.org/~jane."), "see <https://example.org/~jane>.");
    EXPECT_EQ(markdown_text("(HTTP://example.org/a_(b)_c)"), "(<HTTP://example.org/a_(b)_c>)");
    EXPECT_EQ(markdown_text("https://example.org/a, *b*"), "https://example.org/a, \\*b\\*");
    EXPECT_EQ(markdown_text("https://example.org/a*"), "<https://example.org/a>\\*");
    EXPECT_EQ(markdown_text("https://example.org<b>"), "<https://example.org>\\<b>");
    EXPECT_EQ(markdown_text("C:\\https://example.org/~"), "C:\\\\<https://example.org/>\\~");
    EXPECT_EQ(markdown_text("https://example.org/~a&amp;"), "<https://example.org/~a&amp;amp>;");
    EXPECT_EQ(markdown_text("www.example.org/~jane"), "[www.example.org/\\~jane](<http://www.example.org/~jane>)");
    EXPECT_EQ(markdown_text("xwww.example.org/~jane"), "xwww.example.org/\\~jane");
    EXPECT_EQ(markdown_text("www."), "www.");
}

TEST(Filters, CString) {
    EXPECT_EQ(c_string_text("a\"b\\c"), "a\\\"b\\\\c");
    EXPECT_EQ(c_string_text("what?\?/"), "what?\\?/");
    EXPECT_EQ(c_string_text("Größe %s"), "Größe %s");
}

TEST(Filters, CComment) {
    EXPECT_EQ(c_comment_text("a */ b /* c"), "a * / b / * c");
    EXPECT_EQ(c_comment_text("/*/"), "/ * /");
    EXPECT_EQ(c_comment_text("what?\?/"), "what?\? /");
    EXPECT_EQ(c_comment_text("end\\"), "end\\.");
}

TEST(Filters, Make) {
    EXPECT_EQ(make_text("$(HOME) #1"), "$$(HOME) \\#1");
    EXPECT_EQ(make_text("a\\#b"), "a\\\\\\#b");
    EXPECT_EQ(make_text("C:\\x\\"), "C:\\x\\$()");
}

TEST(Filters, CMake) { EXPECT_EQ(cmake_text("\"${x}\" \\ ;#"), "\\\"\\${x}\\\" \\\\ ;#"); }

TEST(Filters, PkgConfig) {
    EXPECT_EQ(pkgconfig_text("${x} #1"), "${dollar}{x} \\#1");
    EXPECT_EQ(pkgconfig_text("a\\#"), "a\\ \\#");
    EXPECT_EQ(pkgconfig_text("a\\"), "a\\.");
}

TEST(Filters, Find) {
    for (const char* name : {"markdown", "c_string", "c_comment", "make", "cmake", "pkgconfig", "raw"}) {
        EXPECT_NE(find_filter(name), nullptr) << name;
    }
    EXPECT_EQ(find_filter("raw")("\\$#"), "\\$#");
    EXPECT_EQ(find_filter("html"), nullptr);
    EXPECT_EQ(find_filter(""), nullptr);
}

// The readers above are written independently from the filters.
TEST(Filters, RandomTextsSurvive) {
    std::mt19937 random(20240101);
    for (int i = 0; i < 20000; ++i) {
        const std::string text = random_text(random);
        EXPECT_EQ(read_markdown(markdown_text(text)), text);
        EXPECT_EQ(read_c_string(c_string_text(text)), text);
        EXPECT_EQ(read_c_string(cmake_text(text)), text);
        EXPECT_EQ(read_make(make_text(text)), text);
        const std::string comment = c_comment_text(text);
        EXPECT_EQ(comment.find("*/"), std::string::npos) << comment;
        EXPECT_EQ(comment.find("/*"), std::string::npos) << comment;
        EXPECT_EQ(comment.find("\?\?/"), std::string::npos) << comment;
        EXPECT_TRUE(comment.empty() || comment.back() != '\\') << comment;
    }
}
