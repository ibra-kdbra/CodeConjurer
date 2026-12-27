// Reading: structure, white space, options, errors and their positions.

#include "support.hpp"

#include <sstream>

using json::ErrorCode;
using test::bytes;
using test::expect_refused;

TEST(Read, KeepsAllDataAndTheOrderOfMembers) {
    const json::Value value = json::read(R"({"motor":{"rpm":3000,"on":true},"tags":["a",null]})");
    EXPECT_EQ(value, json::object({{"motor", json::object({{"rpm", 3000}, {"on", true}})},
                                   {"tags", json::array({"a", nullptr})}}));
    EXPECT_EQ(json::write(json::read(R"({"z":1,"a":2})")), R"({"z":1,"a":2})");
}

TEST(Read, AcceptsEveryKindAsTheOutermostValue) {
    EXPECT_EQ(json::read("7"), 7);
    EXPECT_EQ(json::read("\"text\""), "text");
    EXPECT_TRUE(json::read("null").is_null());
    EXPECT_EQ(json::read("true"), true);
    EXPECT_EQ(json::read("false"), false);
    EXPECT_EQ(json::read("-1.5"), -1.5);
    EXPECT_EQ(json::read("[]"), json::array());
    EXPECT_EQ(json::read("{}"), json::object());
}

TEST(Read, AcceptsWhiteSpaceBetweenAllElements) {
    EXPECT_EQ(json::write(json::read(" \t\r\n[ 1 ,\t{ \"a\"\r:\n[ ] , \"b\" : { } } ] \n")), R"([1,{"a":[],"b":{}}])");
}

TEST(Read, RefusesOtherCharactersAsWhiteSpace) {
    const std::string others[] = {"\f", "\v", "\x01", "\x1F", "\x7F", "\xC2\xA0", "\xE2\x80\xA8", "\xEF\xBB\xBF", bytes("\0")};
    for (const std::string& other : others) {
        expect_refused("[" + other + "1]", ErrorCode::unexpected_character, 1, 2);
        expect_refused("[1" + other + "]", ErrorCode::unexpected_character, 1, 3);
        expect_refused("[1]" + other, ErrorCode::text_after_value, 1, 4);
    }
}

TEST(Read, SkipsAByteOrderMarkAtTheStartOnly) {
    EXPECT_EQ(json::read("\xEF\xBB\xBF[1]"), json::array({1}));
    expect_refused("\xEF\xBB\xBF[x]", ErrorCode::unexpected_character, 1, 2);
    EXPECT_EQ(json::try_read("\xEF\xBB\xBF[x]").error().position()->offset, 4U);
    expect_refused("\xEF\xBB\xBF\xEF\xBB\xBF[1]", ErrorCode::unexpected_character, 1, 1);
    expect_refused("\xEF\xBB\xBF", ErrorCode::no_value, 1, 1);
}

TEST(Read, ReportsATextWithoutAValueInItsOwnWay) {
    expect_refused("", ErrorCode::no_value, 1, 1);
    expect_refused("  ", ErrorCode::no_value, 1, 3);
    expect_refused("\n\t\n", ErrorCode::no_value, 3, 1);
}

TEST(Read, MessagesSayWhatIsWrong) {
    const auto message = [](std::string_view text, const json::ReadOptions& options = {}) {
        const json::ReadResult result = json::try_read(text, options);
        return result ? "no error" : result.error().message();
    };
    EXPECT_EQ(message(" "), "the text has no value");
    EXPECT_EQ(message("[1"), "end of text inside an array");
    EXPECT_EQ(message("{\"a\":"), "end of text inside an object");
    EXPECT_EQ(message("\"a"), "end of text inside a string");
    EXPECT_EQ(message("-"), "end of text inside a number");
    EXPECT_EQ(message("tr"), "end of text inside the word 'true'");
    EXPECT_EQ(message("[1] x"), "expected the end of the text but found 'x'");
    EXPECT_EQ(message("[,1]"), "expected a value but found ','");
    EXPECT_EQ(message("[1 2]"), "expected ',' or ']' but found '2'");
    EXPECT_EQ(message("{\"a\":1 2}"), "expected ',' or '}' but found '2'");
    EXPECT_EQ(message("{a:1}"), "expected a member name in double quotes but found 'a'");
    EXPECT_EQ(message("{\"a\" 1}"), "expected ':' but found '1'");
    EXPECT_EQ(message("nil"), "expected the word 'null' but found 'i'");
    EXPECT_EQ(message("+1"), "a number must not start with '+'");
    EXPECT_EQ(message("01"), "a number must not have a leading zero");
    EXPECT_EQ(message("1.x"), "expected a digit but found 'x'");
    EXPECT_EQ(message("1e400"), "number out of range: it is too large for a double");
    EXPECT_EQ(message("/* */ 1"), "expected a value but found '/'; comments are not allowed");
    EXPECT_EQ(message("\"\\x\""), "unknown escape: 'x' after '\\'");
    EXPECT_EQ(message("\"\\u00g0\""), "expected a hexadecimal digit but found 'g'");
    EXPECT_EQ(message("\"\\udc00\""), "this half of a surrogate pair has no partner");
    EXPECT_EQ(message("\"\t\""), "a tab inside a string must be written as an escape");
    EXPECT_EQ(message("\"\xFF\""), "the text is not UTF-8: byte 0xFF");

    json::ReadOptions options;
    options.max_depth = 1;
    options.max_bytes = 30;
    options.huge_integers = json::HugeIntegers::refuse;
    options.repeated_names = json::RepeatedNames::refuse;
    options.allow_comments = true;
    EXPECT_EQ(message("[[]]", options), "more than 1 levels of arrays and objects");
    EXPECT_EQ(message(std::string(31, ' '), options), "more than 30 bytes");
    EXPECT_EQ(message("18446744073709551616", options), "number out of range: the integer needs more than 64 bits");
    EXPECT_EQ(message("{\"a\":1,\"a\":2}", options), "the member name \"a\" is repeated");
    EXPECT_EQ(message("/* ", options), "end of text inside a comment");
    EXPECT_EQ(message("/ 1", options), "expected a comment, which begins with // or /*");
}

TEST(Read, ReportsCodeAndPosition) {
    struct Case {
        const char* text;
        ErrorCode code;
        std::size_t line;
        std::size_t column;
    };
    const Case cases[] = {
        {"[01]", ErrorCode::invalid_number, 1, 3},
        {"[-]", ErrorCode::invalid_number, 1, 3},
        {"[1,2,]", ErrorCode::unexpected_character, 1, 6},
        {"{\"a\":1,}", ErrorCode::unexpected_character, 1, 8},
        {"[t]", ErrorCode::unexpected_character, 1, 3},
        {"[1,2", ErrorCode::unexpected_end, 1, 5},
        {"[1] x", ErrorCode::text_after_value, 1, 5},
        {"x [1]", ErrorCode::unexpected_character, 1, 1},
        {"{\"a\":1} {\"b\":2}", ErrorCode::text_after_value, 1, 9},
        {"[+1]", ErrorCode::invalid_number, 1, 2},
        {"[.5]", ErrorCode::invalid_number, 1, 2},
        {"[5.]", ErrorCode::invalid_number, 1, 4},
        {"[NaN]", ErrorCode::unexpected_character, 1, 2},
        {"[Infinity]", ErrorCode::unexpected_character, 1, 2},
        {"[-Infinity]", ErrorCode::invalid_number, 1, 3},
        {"['a']", ErrorCode::unexpected_character, 1, 2},
        {"[1 /* one */]", ErrorCode::unexpected_character, 1, 4},
        {"[1 // one\n]", ErrorCode::unexpected_character, 1, 4},
        {"/* */ 1", ErrorCode::unexpected_character, 1, 1},
        {"[,1]", ErrorCode::unexpected_character, 1, 2},
        {"[1,,2]", ErrorCode::unexpected_character, 1, 4},
        {"[1 2]", ErrorCode::unexpected_character, 1, 4},
        {"[1}", ErrorCode::unexpected_character, 1, 3},
        {"{]", ErrorCode::unexpected_character, 1, 2},
        {"]", ErrorCode::unexpected_character, 1, 1},
        {"[1]]", ErrorCode::text_after_value, 1, 4},
        {"{\"a\"}", ErrorCode::unexpected_character, 1, 5},
        {"{\"a\" 1}", ErrorCode::unexpected_character, 1, 6},
        {"{\"a\":}", ErrorCode::unexpected_character, 1, 6},
        {"{\"a\"::1}", ErrorCode::unexpected_character, 1, 6},
        {"{\"a\":1 \"b\":2}", ErrorCode::unexpected_character, 1, 8},
        {"{\"a\":1,,\"b\":2}", ErrorCode::unexpected_character, 1, 8},
        {"{,\"a\":1}", ErrorCode::unexpected_character, 1, 2},
        {"{1:2}", ErrorCode::unexpected_character, 1, 2},
        {"{a:2}", ErrorCode::unexpected_character, 1, 2},
        {"{\"a\":1", ErrorCode::unexpected_end, 1, 7},
        {"{\"a\":", ErrorCode::unexpected_end, 1, 6},
        {"{\"a\"", ErrorCode::unexpected_end, 1, 5},
        {"{\"a", ErrorCode::unexpected_end, 1, 4},
        {"{\"a\":1,", ErrorCode::unexpected_end, 1, 8},
        {"{", ErrorCode::unexpected_end, 1, 2},
        {"[", ErrorCode::unexpected_end, 1, 2},
        {"[1,", ErrorCode::unexpected_end, 1, 4},
        {"nul", ErrorCode::unexpected_end, 1, 4},
        {"nulL", ErrorCode::unexpected_character, 1, 4},
        {"nulll", ErrorCode::text_after_value, 1, 5},
        {"True", ErrorCode::unexpected_character, 1, 1},
        {"[truefalse]", ErrorCode::unexpected_character, 1, 6},
        {"undefined", ErrorCode::unexpected_character, 1, 1},
        {"-", ErrorCode::unexpected_end, 1, 2},
        {"1.", ErrorCode::unexpected_end, 1, 3},
        {"1e", ErrorCode::unexpected_end, 1, 3},
        {"1e+", ErrorCode::unexpected_end, 1, 4},
        {"1.5.5", ErrorCode::text_after_value, 1, 4},
        {"1e5e5", ErrorCode::text_after_value, 1, 4},
        {"0x10", ErrorCode::text_after_value, 1, 2},
        {"1_000", ErrorCode::text_after_value, 1, 2},
        {"--1", ErrorCode::invalid_number, 1, 2},
        {"-01", ErrorCode::invalid_number, 1, 3},
        {"1e.5", ErrorCode::invalid_number, 1, 3},
        {"1ee5", ErrorCode::invalid_number, 1, 3},
        {"1.e5", ErrorCode::invalid_number, 1, 3},
        {"[1,\n 2,\r\n   x]", ErrorCode::unexpected_character, 3, 4},
        {"[\"\xC3\xBC\xF0\x9F\x98\x80\", x]", ErrorCode::unexpected_character, 1, 8},
    };
    for (const Case& test : cases) {
        expect_refused(test.text, test.code, test.line, test.column);
    }
}

TEST(Read, WritesMessagesForPeople) {
    const auto message = [](std::string_view text) { return std::string(json::try_read(text).error().what()); };
    EXPECT_EQ(message("{\n  \"a\": 1,\n  \"b\": 2,\n  \"count\": 12 x"),
              "line 4, column 15: expected ',' or '}' but found 'x'");
    EXPECT_EQ(message("[1,2"), "line 1, column 5: end of text inside an array");
    EXPECT_EQ(message("[t]"), "line 1, column 3: expected the word 'true' but found ']'");
    EXPECT_EQ(message("[']"), "line 1, column 2: expected a value but found \"'\"");
    EXPECT_EQ(message("[\x1B[31m"), "line 1, column 2: expected a value but found U+001B");
    EXPECT_EQ(message("[\xC3\xA9]"), "line 1, column 2: expected a value but found U+00E9");
    EXPECT_EQ(message("[\xFF]"), "line 1, column 2: expected a value but found byte 0xFF");
    EXPECT_EQ(message("[1\n\"a\"]"), "line 2, column 1: expected ',' or ']' but found '\"'");
    EXPECT_EQ(message("[/"), "line 1, column 2: expected a value but found '/'; comments are not allowed");
}

TEST(Read, NeverPutsMuchOrDangerousTextIntoAMessage) {
    json::ReadOptions options;
    options.repeated_names = json::RepeatedNames::refuse;
    const std::string name = "\\u001b]0;" + std::string(500, 'x');
    const std::string message =
        json::try_read("{\"" + name + "\":1,\"" + name + "\":2}", options).error().what();
    EXPECT_NE(message.find("\\u001b]0;"), std::string::npos) << message;
    EXPECT_EQ(message.find('\x1B'), std::string::npos);
    EXPECT_NE(message.find("..."), std::string::npos);
    EXPECT_LT(message.size(), 120U);
}

TEST(Read, PrintableTextShowsWhatIsInvisible) {
    EXPECT_EQ(json::printable("plain \xC3\xBC"), "plain \xC3\xBC");
    EXPECT_EQ(json::printable(bytes("a\0\x1B\x7F\n")), "a\\u0000\\u001b\\u007f\\u000a");
    EXPECT_EQ(json::printable("\xC2\x9B\xE2\x80\xAE\xF3\xA0\x81\x81"), "\\u009b\\u202e\\u{E0041}");
    EXPECT_EQ(json::printable("\xFF\xC3"), "\\xFF\\xC3");
    EXPECT_EQ(json::printable("abcdef", 3), "abc...");
    EXPECT_EQ(json::printable("abc", 3), "abc");
}

TEST(Read, RepeatedNames) {
    const std::string text = R"({"a":1,"b":[1],"\u0061":{"c":2}})";
    json::ReadOptions options;
    EXPECT_EQ(json::write(json::read(text, options)), R"({"a":{"c":2},"b":[1]})");
    options.repeated_names = json::RepeatedNames::use_first;
    EXPECT_EQ(json::write(json::read(text, options)), R"({"a":1,"b":[1]})");
    // The ignored value is still checked, also if names are repeated inside it.
    EXPECT_EQ(json::write(json::read(R"({"a":1,"a":{"b":1,"b":[{"c":1,"c":2}]},"a":[],"d":4})", options)),
              R"({"a":1,"d":4})");
    expect_refused(R"({"a":1,"a":[}]})", ErrorCode::unexpected_character, 1, 13, options);
    options.repeated_names = json::RepeatedNames::refuse;
    expect_refused(text, ErrorCode::repeated_name, 1, 16, options);
    EXPECT_NO_THROW(json::read(R"([{"a":1},{"a":1,"A":2,"":3}])", options));
}

TEST(Read, RepeatedNamesInLargeObjects) {
    std::string text = "{";
    for (int index = 0; index < 100; ++index) {
        text += "\"name" + std::to_string(index % 50) + "\":" + std::to_string(index) + ",";
    }
    text.back() = '}';
    const json::Value last = json::read(text);
    ASSERT_EQ(last.size(), 50U);
    EXPECT_EQ(last["name7"], 57);
    EXPECT_EQ(last.as_object().begin()->name(), "name0");
    json::ReadOptions options;
    options.repeated_names = json::RepeatedNames::use_first;
    EXPECT_EQ(json::read(text, options)["name7"], 7);
    options.repeated_names = json::RepeatedNames::refuse;
    EXPECT_EQ(json::try_read(text, options).error().code(), ErrorCode::repeated_name);
}

TEST(Read, CommentsOnlyWithTheOption) {
    json::ReadOptions options;
    options.allow_comments = true;
    const std::string text = "// first\n/* a * / b */ { /**/ \"a\" /* x */ : // y\r\n 1 , /* \"b\":2, */ \"c\" : [ // z\n ] } // end";
    const json::Value value = json::read(text, options);
    EXPECT_EQ(json::write(value), R"({"a":1,"c":[]})");
    expect_refused(text, ErrorCode::unexpected_character, 1, 1);
    EXPECT_EQ(json::read("[\"// no comment /* */\"]", options), json::array({"// no comment /* */"}));

    expect_refused("// nothing else", ErrorCode::no_value, 1, 16, options);
    expect_refused("[1 /* open", ErrorCode::unexpected_end, 1, 11, options);
    expect_refused("[1 /* open *", ErrorCode::unexpected_end, 1, 13, options);
    expect_refused("[1 /", ErrorCode::unexpected_end, 1, 5, options);
    expect_refused("[1 / 2]", ErrorCode::unexpected_character, 1, 4, options);
    expect_refused("[1 # 2]", ErrorCode::unexpected_character, 1, 4, options);
    expect_refused("[1,]", ErrorCode::unexpected_character, 1, 4, options);
    expect_refused("/* \xFF */ 1", ErrorCode::invalid_utf8, 1, 4, options);
}

TEST(Read, TrailingCommasOnlyWithTheOption) {
    json::ReadOptions options;
    options.allow_trailing_commas = true;
    EXPECT_EQ(json::write(json::read("[1,{\"a\":[2 , ] , } ,\n]", options)), R"([1,{"a":[2]}])");
    expect_refused("[,]", ErrorCode::unexpected_character, 1, 2, options);
    expect_refused("[1,,]", ErrorCode::unexpected_character, 1, 4, options);
    expect_refused("{,}", ErrorCode::unexpected_character, 1, 2, options);
    expect_refused("[1],", ErrorCode::text_after_value, 1, 4, options);
    expect_refused("[1,/**/]", ErrorCode::unexpected_character, 1, 4, options);
    options.allow_comments = true;
    EXPECT_EQ(json::read("[1,/**/]", options), json::array({1}));
}

TEST(Read, LimitOfTheSize) {
    json::ReadOptions options;
    options.max_bytes = 5;
    EXPECT_NO_THROW(json::read("[1,2]", options));
    test::expect_code(ErrorCode::input_too_large, [&] { json::read("[1,2] ", options); });
    std::istringstream stream("[1,2] ");
    EXPECT_EQ(json::try_read(stream, options).error().code(), ErrorCode::input_too_large);
}

TEST(Read, FromStreams) {
    std::istringstream stream("{\"a\": [1, 2]}\n");
    EXPECT_EQ(json::read(stream), json::object({{"a", json::array({1, 2})}}));

    // More than one buffer, and a NUL that does not end anything.
    const std::string large = "[\"" + std::string(100000, 'x') + "\"]";
    std::istringstream second(large);
    EXPECT_EQ(json::read(second)[0].as_string().size(), 100000U);
    std::istringstream third(bytes("[1]\0"));
    EXPECT_EQ(json::try_read(third).error().code(), ErrorCode::text_after_value);

    std::istringstream failed("[1]");
    failed.setstate(std::ios::failbit);
    EXPECT_EQ(json::try_read(failed).error().code(), ErrorCode::cannot_read);
    test::expect_code(ErrorCode::cannot_read, [&] { json::read(failed); });
}

TEST(Read, StreamThatFailsInTheMiddle) {
    struct Failing : std::streambuf {
        int_type underflow() override { throw std::runtime_error("disk on fire"); }
    } buffer;
    std::istream stream(&buffer);
    const json::ReadResult result = json::try_read(stream);
    ASSERT_FALSE(result);
    EXPECT_EQ(result.error().code(), ErrorCode::cannot_read);
    EXPECT_NE(result.error().message().find("disk on fire"), std::string::npos);
}

TEST(Read, ResultHoldsAValueOrAnError) {
    json::ReadResult good = json::try_read("[1]");
    ASSERT_TRUE(good);
    EXPECT_TRUE(good.ok());
    EXPECT_EQ(good.value(), json::array({1}));
    good.value().append(2);
    EXPECT_EQ(std::move(good).value(), json::array({1, 2}));
    EXPECT_THROW(static_cast<void>(json::try_read("1").error()), std::logic_error);

    const json::ReadResult bad = json::try_read("[1");
    ASSERT_FALSE(bad);
    test::expect_code(ErrorCode::unexpected_end, [&] { static_cast<void>(bad.value()); });
}

TEST(Read, ErrorIsAStandardExceptionWithStableNames) {
    try {
        json::read("[");
        FAIL();
    } catch (const std::exception& error) {
        EXPECT_STREQ(error.what(), "line 1, column 2: end of text inside an array");
    }
    EXPECT_EQ(static_cast<int>(ErrorCode::unexpected_end), 2);
    EXPECT_EQ(json::to_string(ErrorCode::unexpected_end), "unexpected_end");
    EXPECT_EQ(json::to_string(ErrorCode::invalid_table), "invalid_table");
    EXPECT_EQ(json::to_string(static_cast<ErrorCode>(9999)), "unknown");
}

TEST(Read, NullPointerIsAnError) {
    const char* const nothing = nullptr;
    test::expect_code(ErrorCode::null_pointer, [&] { json::read(nothing); });
}
