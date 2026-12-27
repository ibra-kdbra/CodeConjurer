// Writing: escapes, layouts, options, errors and streams.

#include "support.hpp"

#include <cstdio>
#include <iomanip>
#include <limits>
#include <sstream>

using json::ErrorCode;
using json::Layout;
using json::Value;
using json::WriteOptions;
using test::bytes;

namespace {

WriteOptions indented(unsigned width = 2) {
    WriteOptions options;
    options.layout = Layout::spaces;
    options.indent_width = width;
    return options;
}

}  // namespace

TEST(Writing, EscapesWhatMustBeEscaped) {
    EXPECT_EQ(json::write(Value("say \"hi\" \\ /")), R"("say \"hi\" \\ /")");
    EXPECT_EQ(json::write(Value("\b\f\n\r\t")), R"("\b\f\n\r\t")");
    for (int code = 0; code < 0x20; ++code) {
        if (std::string_view("\b\f\n\r\t").find(static_cast<char>(code)) != std::string_view::npos) {
            continue;
        }
        char expected[16];
        std::snprintf(expected, sizeof expected, "\"\\u%04x\"", static_cast<unsigned>(code));
        EXPECT_EQ(json::write(Value(std::string(1, static_cast<char>(code)))), expected);
    }
    EXPECT_EQ(json::write(Value("\x7F")), "\"\x7F\"");
    EXPECT_EQ(json::write(json::object({{"line\n\"quote\"", 1}})), R"({"line\n\"quote\"":1})");
    EXPECT_EQ(json::write(Value("\xC3\xBC\xF0\x9F\x98\x80")), "\"\xC3\xBC\xF0\x9F\x98\x80\"");
}

TEST(Writing, AsciiOnly) {
    WriteOptions options;
    options.ascii_only = true;
    EXPECT_EQ(json::write(Value("a\xC3\xBC\xE2\x82\xAC\xF0\x9F\x98\x80\xF4\x8F\xBF\xBF"), options),
              R"("a\u00fc\u20ac\ud83d\ude00\udbff\udfff")");
    EXPECT_EQ(json::write(json::object({{"\xC3\xBC", 1}}), options), R"({"\u00fc":1})");
}

TEST(Writing, ForWebPages) {
    WriteOptions options;
    options.escape_for_html = true;
    const Value value = json::object({{"<k>", "</script> & \xE2\x80\xA8\xE2\x80\xA9 \xC3\xBC"}});
    EXPECT_EQ(json::write(value, options), "{\"\\u003ck\\u003e\":\"\\u003c/script\\u003e \\u0026 \\u2028\\u2029 \xC3\xBC\"}");
    EXPECT_EQ(json::read(json::write(value, options)), value);
    EXPECT_NE(json::write(value).find("</script>"), std::string::npos);
}

TEST(Writing, Layouts) {
    const Value value = json::read(R"({"a":[1,2],"b":{},"c":[]})");
    EXPECT_EQ(json::write(value), R"({"a":[1,2],"b":{},"c":[]})");
    EXPECT_EQ(json::write(value, indented()), "{\n  \"a\": [\n    1,\n    2\n  ],\n  \"b\": {},\n  \"c\": []\n}");
    EXPECT_EQ(json::write(value, indented(0)), "{\n\"a\": [\n1,\n2\n],\n\"b\": {},\n\"c\": []\n}");
    WriteOptions tabs;
    tabs.layout = Layout::tabs;
    EXPECT_EQ(json::write(value, tabs), "{\n\t\"a\": [\n\t\t1,\n\t\t2\n\t],\n\t\"b\": {},\n\t\"c\": []\n}");
    EXPECT_EQ(json::write(json::object(), indented()), "{}");
    EXPECT_EQ(json::write(json::array(), tabs), "[]");
    EXPECT_EQ(json::write(Value(1), indented()), "1");
}

TEST(Writing, FinalLineBreak) {
    WriteOptions options;
    options.final_line_break = true;
    EXPECT_EQ(json::write(json::array({1}), options), "[1]\n");
    options.layout = Layout::spaces;
    EXPECT_EQ(json::write(json::array({1}), options), "[\n  1\n]\n");
}

TEST(Writing, SortedNamesOnAllLevels) {
    WriteOptions options;
    options.sort_names = true;
    // U+FF5E comes before U+1F600 by code point, but not by UTF-16 unit.
    const Value value = json::read(
        "{\"b\":[{\"d\":1,\"c\":2}],\"a\":3,\"\":0,\"B\":4,\"\xF0\x9F\x98\x80\":5,\"\xEF\xBD\x9E\":6,\"ab\":{\"y\":1,\"x\":2}}");
    EXPECT_EQ(json::write(value, options), "{\"\":0,\"B\":4,\"a\":3,\"ab\":{\"x\":2,\"y\":1},\"b\":[{\"c\":2,\"d\":1}],"
                                           "\"\xEF\xBD\x9E\":6,\"\xF0\x9F\x98\x80\":5}");
    EXPECT_EQ(value.as_object().begin()->name(), "b") << "the value itself is not sorted";
}

TEST(Writing, SimpleArraysOnOneLine) {
    WriteOptions options = indented();
    const Value value = json::read(R"({"ab":[1,2.5,"\u00fc"],"nested":[[1,2],{"x":[]}],"none":[]})");
    //  `  "ab": [1, 2.5, "ü"]` has 21 characters.
    options.one_line_width = 21;
    EXPECT_EQ(json::write(value, options),
              "{\n  \"ab\": [1, 2.5, \"\xC3\xBC\"],\n  \"nested\": [\n    [1, 2],\n    {\n      \"x\": []\n    }\n  ],\n"
              "  \"none\": []\n}");
    options.one_line_width = 20;
    EXPECT_EQ(json::write(value["ab"], options), "[1, 2.5, \"\xC3\xBC\"]");
    EXPECT_EQ(json::write(json::object({{"ab", value["ab"]}}), options),
              "{\n  \"ab\": [\n    1,\n    2.5,\n    \"\xC3\xBC\"\n  ]\n}");
    options.layout = Layout::compact;
    EXPECT_EQ(json::write(value["ab"], options), "[1,2.5,\"\xC3\xBC\"]");
}

TEST(Writing, NoLineEndsWithASpaceInAnyLayout) {
    test::Generator generator(5);
    for (int count = 0; count < 200; ++count) {
        const Value value = generator.value(4);
        for (const std::size_t width : {0U, 30U}) {
            for (const Layout layout : {Layout::spaces, Layout::tabs}) {
                WriteOptions options;
                options.layout = layout;
                options.one_line_width = width;
                const std::string text = json::write(value, options);
                ASSERT_EQ(text.find(" \n"), std::string::npos) << text;
                ASSERT_EQ(text.find("\t\n"), std::string::npos) << text;
                ASSERT_TRUE(test::identical(json::read(text), value)) << text;
            }
        }
    }
}

TEST(Writing, InvalidUtf8NamesThePathOrIsReplaced) {
    const Value value = json::object({{"list", json::array({"good", "bad \xC3(\xE2\x82\xFF"})}});
    const std::optional<json::Error> error = test::error_of([&] { json::write(value); });
    ASSERT_TRUE(error);
    EXPECT_EQ(error->code(), ErrorCode::invalid_utf8);
    EXPECT_EQ(error->path(), "/list/1");
    EXPECT_STREQ(error->what(), "/list/1: the string is not UTF-8: byte 0xC3 at offset 4");

    WriteOptions options;
    options.replace_invalid_utf8 = true;
    // One U+FFFD for each group of bytes that could have begun a character.
    EXPECT_EQ(json::write(value["list"][1], options), "\"bad \xEF\xBF\xBD(\xEF\xBF\xBD\xEF\xBF\xBD\"");
    options.ascii_only = true;
    EXPECT_EQ(json::write(value["list"][1], options), R"("bad \ufffd(\ufffd\ufffd")");

    const Value name = json::object({{"a", json::object({{"\xFF", 1}})}});
    const std::optional<json::Error> in_name = test::error_of([&] { json::write(name); });
    ASSERT_TRUE(in_name);
    EXPECT_EQ(in_name->path(), "/a/\xFF");
    EXPECT_STREQ(in_name->what(), "/a/\\xFF: the string is not UTF-8: byte 0xFF at offset 0");
}

TEST(Writing, NumbersWithoutANotation) {
    const double infinity = std::numeric_limits<double>::infinity();
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const Value value = json::object({{"a", json::array({1, json::object({{"b", nan}})})}, {"c", infinity}, {"d", -infinity}});
    WriteOptions sorted = indented();
    sorted.sort_names = true;
    for (const WriteOptions& options : {WriteOptions(), indented(), sorted}) {
        const std::optional<json::Error> error = test::error_of([&] { json::write(value, options); });
        ASSERT_TRUE(error);
        EXPECT_EQ(error->code(), ErrorCode::not_finite);
        EXPECT_EQ(error->path(), "/a/1/b");
    }
    WriteOptions one_line = indented();
    one_line.one_line_width = 80;
    EXPECT_EQ(test::error_of([&] { json::write(json::object({{"x", json::array({1, nan})}}), one_line); })->path(), "/x/1");
    EXPECT_STREQ(test::error_of([&] { json::write(Value(infinity)); })->what(), "JSON has no notation for infinity");

    WriteOptions options;
    options.non_finite_as_null = true;
    EXPECT_EQ(json::write(value, options), R"({"a":[1,{"b":null}],"c":null,"d":null})");
}

TEST(Writing, StreamSettingsHaveNoEffectAndStay) {
    const Value value = json::read(R"([255,-255,1.5,100000000.5,true,"x"])");
    std::ostringstream stream;
    stream << std::hex << std::showbase << std::uppercase << std::showpos << std::boolalpha << std::fixed
           << std::setprecision(1) << std::setfill('*') << std::left;
    const std::ios_base::fmtflags flags = stream.flags();
    stream << value;
    json::write(stream, value);
    EXPECT_EQ(stream.str(), R"([255,-255,1.5,100000000.5,true,"x"][255,-255,1.5,100000000.5,true,"x"])");
    EXPECT_EQ(stream.flags(), flags);
    EXPECT_EQ(stream.precision(), 1);
    EXPECT_EQ(stream.fill(), '*');
    stream.str("");
    stream << std::setw(30);
    json::write(stream, Value(5));
    EXPECT_EQ(stream.str(), "5");
    EXPECT_EQ(stream.width(), 30);
}

TEST(Writing, ArraysAndObjectsGoToStreamsToo) {
    const Value value = json::read(R"([[1],{"a":2}])");
    std::ostringstream stream;
    stream << value[0].as_array() << value[1].as_object();
    EXPECT_EQ(stream.str(), R"([1]{"a":2})");
}

TEST(Writing, StreamThatFails) {
    struct Full : std::streambuf {
    } buffer;
    std::ostream stream(&buffer);
    test::expect_code(ErrorCode::cannot_write, [&] { json::write(stream, Value(1)); });
    EXPECT_TRUE(stream.fail());
    test::expect_code(ErrorCode::cannot_write, [&] { json::write(stream, Value(1)); });

    std::ostream strict(&buffer);
    strict.exceptions(std::ios::badbit);
    test::expect_code(ErrorCode::cannot_write, [&] { json::write(strict, Value(1)); });

    std::ostream other(&buffer);
    other << Value(1);
    EXPECT_TRUE(other.bad());
}

TEST(Writing, NothingIsWrittenForAValueThatCannotBe) {
    std::ostringstream stream;
    const Value value = json::array({1, 2, std::numeric_limits<double>::infinity()});
    test::expect_code(ErrorCode::not_finite, [&] { json::write(stream, value); });
    EXPECT_EQ(stream.str(), "");
}

// ---- Round trips

TEST(RoundTrip, TextValueTextInEachLayout) {
    test::Generator generator(424242);
    for (int count = 0; count < 3000; ++count) {
        const Value value = generator.value(5);
        for (int variant = 0; variant < 16; ++variant) {
            WriteOptions options;
            options.layout = variant % 4 == 0 ? Layout::compact : variant % 4 == 1 ? Layout::tabs : Layout::spaces;
            options.indent_width = 3;
            options.one_line_width = variant % 4 == 3 ? 40 : 0;
            options.ascii_only = (variant & 4) != 0;
            options.escape_for_html = (variant & 8) != 0;
            options.final_line_break = (variant & 8) != 0;
            const std::string text = json::write(value, options);
            const Value again = json::read(text);
            ASSERT_TRUE(test::identical(again, value)) << text;
            ASSERT_EQ(json::write(again, options), text);
        }
        ASSERT_EQ(value, Value(value));
    }
}

TEST(RoundTrip, LenientTextIsWrittenAsStrictJson) {
    json::ReadOptions options;
    options.allow_comments = true;
    options.allow_trailing_commas = true;
    options.replace_lone_surrogates = true;
    const Value value = json::read("{/**/\"a\":[1,2,],\"b\":\"\\ud800\",} // end", options);
    EXPECT_EQ(json::write(json::read(json::write(value))), "{\"a\":[1,2],\"b\":\"\xEF\xBF\xBD\"}");
}
