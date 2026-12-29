#include "core/template.hpp"

#include <gtest/gtest.h>

#include <random>

using namespace cgen;

namespace {

Values example_values() {
    Values values;
    values.add_text("name", "outer");
    values.add_text("empty", "");
    values.add_free_text("title", "a*b");
    values.add_free_text("no_title", "");
    values.add_condition("yes", true);
    values.add_condition("no", false);
    values.add_list("items", {"name", "note"},
                    {{{"name", "one"}, {"note", "1"}}, {{"name", "two"}, {"note", "2"}}});
    values.add_list("nothing", {"name"}, {});
    return values;
}

std::string expand(const std::string& source) { return expand_template(source, "FILE", example_values()); }

std::string error_of(const std::string& source) {
    try {
        expand(source);
    } catch (const Failure& error) {
        return error.what();
    }
    return "no error";
}

}  // namespace

TEST(Template, Text) {
    EXPECT_EQ(expand(""), "");
    EXPECT_EQ(expand("a { } }} {b\n\n"), "a { } }} {b\n\n");
    EXPECT_EQ(expand("{{lbrace}}name}}"), "{{name}}");
}

TEST(Template, Values) {
    EXPECT_EQ(expand("<{{name}}|{{ name }}|{{empty}}>"), "<outer|outer|>");
    EXPECT_EQ(expand("{{title|markdown}} {{title|raw}} {{ title | c_string }}"), "a\\*b a*b a*b");
    EXPECT_EQ(expand("{{name|cmake}}"), "outer");
}

TEST(Template, FiltersInARow) {
    Values values;
    values.add_free_text("text", "$#");
    EXPECT_EQ(expand_template("{{text|pkgconfig|make}}", "FILE", values), "$${dollar}\\\\\\#");
}

// ${...} of make, CMake and the shell around a value.
TEST(Template, MoreThanTwoBraces) {
    EXPECT_EQ(expand("${{{name}}}"), "${outer}");
    EXPECT_EQ(expand("{{{{name}}_X}"), "{{outer_X}");
}

TEST(Template, Conditions) {
    EXPECT_EQ(expand("{{#yes}}a{{/yes}}{{^yes}}b{{/yes}}"), "a");
    EXPECT_EQ(expand("{{#no}}a{{/no}}{{^no}}b{{/no}}"), "b");
    EXPECT_EQ(expand("{{#yes}}{{#no}}a{{/no}}{{^no}}b{{#yes}}c{{/yes}}{{/no}}{{/yes}}d"), "bcd");
    // A text counts as true if it is not empty.
    EXPECT_EQ(expand("{{#name}}a{{/name}}{{#empty}}b{{/empty}}{{^no_title}}c{{/no_title}}"), "ac");
}

TEST(Template, Lists) {
    EXPECT_EQ(expand("{{#items}}{{name}}={{note}};{{/items}}{{name}}"), "one=1;two=2;outer");
    EXPECT_EQ(expand("{{^items}}none{{/items}}{{^nothing}}none{{/nothing}}{{#nothing}}{{name}}{{/nothing}}"), "none");
    EXPECT_EQ(expand("{{#items}}{{#yes}}{{name|make}}{{/yes}}{{/items}}"), "onetwo");
}

TEST(Template, Comments) {
    EXPECT_EQ(expand("a{{! {{ not a tag | }}b"), "ab");
    EXPECT_EQ(expand("a\n{{! two\nlines }}\nb\n"), "a\nb\n");
}

TEST(Template, LinesWithOnlyOneTagDisappear) {
    EXPECT_EQ(expand("a\n{{#yes}}\nb\n{{/yes}}\nc\n"), "a\nb\nc\n");
    EXPECT_EQ(expand("a\n  {{#no}}  \nb\n\t{{/no}}\t\r\nc\n"), "a\nc\n");
    EXPECT_EQ(expand("{{#yes}}\na\n{{/yes}}"), "a\n");
    EXPECT_EQ(expand("{{! x }}\n"), "");
    // Two tags, or a tag and text: the line stays.
    EXPECT_EQ(expand("{{#yes}}{{/yes}}\nb"), "\nb");
    EXPECT_EQ(expand("a {{#yes}}\nb{{/yes}}\n"), "a \nb\n");
    EXPECT_EQ(expand("{{name}}\n"), "outer\n");
    EXPECT_EQ(expand("{{empty}}\n"), "\n");
}

TEST(Template, ErrorsWithPlace) {
    EXPECT_EQ(error_of("a\n  {{wrong}}"), "FILE:2:3: unknown value 'wrong'");
    EXPECT_EQ(error_of("{{name|html}}"), "FILE:1:1: unknown filter 'html'");
    EXPECT_EQ(error_of("{{name|}}"), "FILE:1:1: unknown filter ''");
    EXPECT_EQ(error_of("x{{name"), "FILE:1:2: the tag is not closed with }}");
    EXPECT_EQ(error_of("{{}}"), "FILE:1:1: the tag has no name");
    EXPECT_EQ(error_of("{{a b}}"), "FILE:1:1: 'a b' is not a name");
    EXPECT_EQ(error_of("\n\n{{#yes}}\nx"), "FILE:3:1: the section 'yes' is not closed");
    EXPECT_EQ(error_of("x{{/yes}}"), "FILE:1:2: the section 'yes' is closed, but was not opened");
    EXPECT_EQ(error_of("{{#yes}}{{#no}}{{/yes}}{{/no}}"),
              "FILE:1:16: the section 'yes' is closed, but 'no' has to be closed first");
    EXPECT_EQ(error_of("{{title}}").rfind("FILE:1:1: 'title' can contain any character and needs a filter", 0), 0U);
    EXPECT_EQ(error_of("{{yes}}").rfind("FILE:1:1: 'yes' has no text", 0), 0U);
    EXPECT_EQ(error_of("{{items}}").rfind("FILE:1:1: 'items' has no text", 0), 0U);
    EXPECT_EQ(error_of("{{note}}"), "FILE:1:1: unknown value 'note'");
    EXPECT_EQ(error_of("{{lbrace|raw}}"), "FILE:1:1: 'lbrace' has no filter");
    EXPECT_EQ(error_of("{{#items}}{{#items}}{{/items}}{{/items}}"), "FILE:1:11: the list 'items' is repeated inside itself");
}

// Errors are found even in a part that is left out.
TEST(Template, PartsThatAreLeftOutAreChecked) {
    EXPECT_EQ(error_of("{{#no}}{{wrong}}{{/no}}"), "FILE:1:8: unknown value 'wrong'");
    EXPECT_EQ(error_of("{{#nothing}}{{note}}{{/nothing}}"), "FILE:1:13: unknown value 'note'");
}

TEST(Template, Depth) {
    const auto nested = [](int depth) {
        std::string begin;
        std::string end;
        for (int i = 0; i < depth; ++i) {
            begin += "{{#yes}}";
            end += "{{/yes}}";
        }
        return begin + "x" + end;
    };
    EXPECT_EQ(expand(nested(32)), "x");
    EXPECT_EQ(error_of(nested(33)), "FILE:1:257: more than 32 sections inside each other");
    EXPECT_NE(error_of(nested(100000)), "no error");
}

TEST(Template, SizeOfTheResult) {
    EXPECT_EQ(expand(std::string(max_file_size, 'x')).size(), max_file_size);
    EXPECT_EQ(error_of(std::string(max_file_size + 1, 'x')), "FILE: the result is larger than 1048576 bytes");
    std::string many = "{{#items}}" + std::string(max_file_size / 2 + 1, 'x') + "{{/items}}";
    EXPECT_NE(error_of(many), "no error");
    // Each filter doubles the text; without a limit after each of them no memory would be enough.
    Values values;
    values.add_free_text("text", "$");
    std::string filters;
    for (int i = 0; i < 64; ++i) {
        filters += "|make";
    }
    EXPECT_THROW(expand_template("{{text" + filters + "}}", "FILE", values), Failure);
}

// Whatever the input is, the result is a text or an error with a place.
TEST(Template, RandomInput) {
    const std::vector<std::string> parts = {"{{", "}}", "{", "}", "#", "^", "/", "!", "|", " ", "\n", "yes", "no", "items",
                                            "name", "title", "raw", "make", "lbrace", "x", "\t", std::string(1, '\0')};
    std::mt19937 random(7);
    int results = 0;
    for (int i = 0; i < 50000; ++i) {
        std::string source;
        for (std::size_t n = random() % 14; n > 0; --n) {
            source += parts[random() % parts.size()];
        }
        try {
            expand(source);
            ++results;
        } catch (const TemplateError& error) {
            EXPECT_EQ(std::string(error.what()).rfind("FILE:", 0), 0U);
        }
    }
    EXPECT_GT(results, 1000);
}
