// Strings in a text: escapes, surrogates, control characters and UTF-8.

#include "support.hpp"

#include <cstdio>

using json::ErrorCode;
using test::bytes;
using test::expect_refused;

namespace {

std::string string_in(const std::string& content, const json::ReadOptions& options = {}) {
    return json::read("[\"" + content + "\"]", options)[0].as_string();
}

std::string hex_escape(unsigned unit, bool upper) {
    char buffer[8];
    std::snprintf(buffer, sizeof buffer, upper ? "\\u%04X" : "\\u%04x", unit & 0xFFFFU);
    return buffer;
}

}  // namespace

TEST(Strings, SimpleEscapes) {
    EXPECT_EQ(string_in(R"(say \"hi\")"), "say \"hi\"");
    EXPECT_EQ(string_in(R"(\\)"), "\\");
    EXPECT_EQ(string_in(R"(\/)"), "/");
    EXPECT_EQ(string_in(R"(\b\f\n\r\t)"), "\b\f\n\r\t");
    EXPECT_EQ(string_in(R"(\u00fc\n)"), "\xC3\xBC\n");
    EXPECT_EQ(string_in(R"(a\\nb)"), "a\\nb");
    EXPECT_EQ(json::read(R"({"\u0061\t":1})").as_object().begin()->name(), "a\t");
}

TEST(Strings, EveryOtherEscapeIsRefusedAtItsLetter) {
    for (int letter = 0x20; letter < 0x7F; ++letter) {
        const char character = static_cast<char>(letter);
        if (std::string_view("\"\\/bfnrtu").find(character) != std::string_view::npos) {
            continue;
        }
        expect_refused(std::string("[\"\\") + character + "\"]", ErrorCode::invalid_escape, 1, 4);
    }
    expect_refused("[\"\\\n\"]", ErrorCode::invalid_escape, 1, 4);
    expect_refused("[\"\\", ErrorCode::unexpected_end, 1, 4);
}

TEST(Strings, HexadecimalEscapesForEveryCodeUnit) {
    for (unsigned unit = 0; unit <= 0xFFFF; ++unit) {
        if (unit >= 0xD800 && unit <= 0xDFFF) {
            continue;
        }
        const std::string text = string_in(hex_escape(unit, unit % 2 == 0));
        // Written back as an escape it must be the same unit again.
        json::WriteOptions options;
        options.ascii_only = true;
        const std::string written = json::write(json::Value(text), options);
        if (unit >= 0x80) {
            ASSERT_EQ(written, "\"" + hex_escape(unit, false) + "\"");
        } else {
            ASSERT_EQ(text, std::string(1, static_cast<char>(unit)));
        }
    }
}

TEST(Strings, IncompleteHexadecimalEscapes) {
    expect_refused(R"(["\u"])", ErrorCode::invalid_escape, 1, 5);
    expect_refused(R"(["\u12"])", ErrorCode::invalid_escape, 1, 7);
    expect_refused(R"(["\u12G4"])", ErrorCode::invalid_escape, 1, 7);
    expect_refused(R"(["\u 123"])", ErrorCode::invalid_escape, 1, 5);
    expect_refused(R"(["\u+123"])", ErrorCode::invalid_escape, 1, 5);
    expect_refused(R"(["\U0041"])", ErrorCode::invalid_escape, 1, 4);
    expect_refused(R"(["\u004)", ErrorCode::unexpected_end, 1, 8);
}

TEST(Strings, SurrogatePairs) {
    EXPECT_EQ(string_in(R"(\ud83d\ude00)"), "\xF0\x9F\x98\x80");
    EXPECT_EQ(string_in(R"(\uD800\uDC00)"), "\xF0\x90\x80\x80");
    EXPECT_EQ(string_in(R"(\uDBFF\uDFFF)"), "\xF4\x8F\xBF\xBF");
}

TEST(Strings, SurrogatesWithoutAPartner) {
    struct Case {
        const char* content;
        std::size_t column;
        const char* replaced;
    };
    const Case cases[] = {
        {R"(a\ud83d)", 4, "a\xEF\xBF\xBD"},
        {R"(\ude00)", 3, "\xEF\xBF\xBD"},
        {R"(\ud83dx)", 3, "\xEF\xBF\xBDx"},
        {R"(\ud83d\n)", 3, "\xEF\xBF\xBD\n"},
        {R"(\ud83d\u0041)", 3, "\xEF\xBF\xBD" "A"},
        {R"(\ude00\ud83d)", 3, "\xEF\xBF\xBD\xEF\xBF\xBD"},
        {R"(\ud83d\ud83d\ude00)", 3, "\xEF\xBF\xBD\xF0\x9F\x98\x80"},
        {R"(\ud83d\ude00\ude00)", 15, "\xF0\x9F\x98\x80\xEF\xBF\xBD"},
    };
    json::ReadOptions replace;
    replace.replace_lone_surrogates = true;
    for (const Case& test : cases) {
        expect_refused(std::string("[\"") + test.content + "\"]", ErrorCode::invalid_surrogate, 1, test.column);
        EXPECT_EQ(string_in(test.content, replace), test.replaced) << test.content;
    }
    expect_refused(R"(["\ud83d)", ErrorCode::unexpected_end, 1, 9);
    expect_refused(R"(["\ud83d\)", ErrorCode::unexpected_end, 1, 10);
    expect_refused(R"(["\ud83d\uZZZZ"])", ErrorCode::invalid_escape, 1, 11);
}

TEST(Strings, ControlCharactersMustBeEscaped) {
    for (int code = 0; code < 0x20; ++code) {
        const std::string raw(1, static_cast<char>(code));
        expect_refused("[\"a" + raw + "\"]", ErrorCode::control_character, 1, 4);
        EXPECT_EQ(string_in(hex_escape(static_cast<unsigned>(code), true)), raw);
    }
    EXPECT_EQ(string_in("\x7F"), "\x7F");
}

TEST(Strings, NulIsACharacterLikeOthers) {
    const std::string text = string_in(R"(a\u0000b)");
    EXPECT_EQ(text, bytes("a\0b"));
    EXPECT_EQ(text.size(), 3U);
    EXPECT_EQ(json::write(json::Value(text)), R"("a\u0000b")");
    const json::Value object = json::read(R"({"a\u0000":1,"a":2,"a\u0000\u0000":3})");
    EXPECT_EQ(object.size(), 3U);
    EXPECT_EQ(object[bytes("a\0")], 1);
}

TEST(Strings, ValidUtf8AtTheLimitsOfEachLength) {
    const char* const valid[] = {
        "\x7F", "\xC2\x80", "\xDF\xBF", "\xE0\xA0\x80", "\xED\x9F\xBF", "\xEE\x80\x80", "\xEF\xBF\xBF",
        "\xF0\x90\x80\x80", "\xF4\x8F\xBF\xBF",
    };
    for (const char* const text : valid) {
        EXPECT_EQ(string_in(text), text);
    }
}

TEST(Strings, InvalidUtf8IsRefusedWhereItBegins) {
    const std::string invalid[] = {
        "\x80",              // a continuation without a start
        "\xBF",
        "\xC0\x80",          // overlong forms
        "\xC1\xBF",
        "\xE0\x80\x80",
        "\xE0\x9F\xBF",
        "\xF0\x80\x80\x80",
        "\xF0\x8F\xBF\xBF",
        "\xED\xA0\x80",      // surrogates
        "\xED\xBF\xBF",
        "\xF4\x90\x80\x80",  // above U+10FFFF
        "\xF5\x80\x80\x80",
        "\xFE",
        "\xFF",
        "\xC3",              // cut off
        "\xE2\x82",
        "\xF0\x9F\x98",
        "\xC3(",             // the wrong continuation
        "\xE2(\xA1",
        "\xE2\x82(",
        "\xF0\x9F(\x80",
        "\xF0\x9F\x98(",
    };
    for (const std::string& sequence : invalid) {
        expect_refused("[\n\"\xC3\xBC" + sequence + "\"]", ErrorCode::invalid_utf8, 2, 3);
        expect_refused("[\n\"\xC3\xBC" + sequence, ErrorCode::invalid_utf8, 2, 3);
        expect_refused("{\"" + sequence + "\":1}", ErrorCode::invalid_utf8, 1, 3);
    }
}

TEST(Strings, BracketsAndBracesInsideStringsAreText) {
    const json::Value value = json::read(R"({"a":{"b":"}]{["},"c":["]","}",{"d":"\"}"}]})");
    EXPECT_EQ(value["a"]["b"], "}]{[");
    EXPECT_EQ(value["c"][2]["d"], "\"}");
}
