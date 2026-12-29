#include "core/json.h"

#include <gtest/gtest.h>

#include "core/model.h"

namespace vitefa {
namespace {

std::string problem(std::string_view text, JsonOuter outer = JsonOuter::any) {
  const JsonError error = check_json(text, outer);
  return error.empty() ? "" : error.message();
}

TEST(Json, ValidTexts) {
  for (const char* text :
       {"0", "-0", "1e400", "-1.5E-3", "10", "true", "false", "null", "\"\"", "\"a\\u00e9\\n\\/\"", "\"\\ud83d\\ude00\"", "[]", "{}", " [ 1 , 2 ] ",
        "[443, 8443]", "{\"cpu\": 2, \"swap\": false}", "[1,[2,3]]", "{\"a\":{\"a\":1},\"b\":{\"a\":1}}", "\r\n\t[\n]", "\"\x7F\"", "\"\xC3\xA9\""}) {
    EXPECT_EQ(problem(text), "") << text;
  }
}

TEST(Json, InvalidTextsWithPosition) {
  const struct {
    const char* text;
    const char* problem;
  } cases[] = {
      {"", "line 1, column 1: the text ends where a value was expected"},
      {"   ", "line 1, column 4: the text ends where a value was expected"},
      {"01", "line 1, column 2: a number must not start with 0"},
      {"-", "line 1, column 2: expected a digit"},
      {"+1", "line 1, column 1: expected a value"},
      {".5", "line 1, column 1: expected a value"},
      {"1.", "line 1, column 3: expected a digit after '.'"},
      {"1e", "line 1, column 3: expected a digit in the exponent"},
      {"0x10", "line 1, column 2: unexpected text after the value"},
      {"NaN", "line 1, column 1: expected a value"},
      {"tru", "line 1, column 1: expected a value"},
      {"True", "line 1, column 1: expected a value"},
      {"[1,]", "line 1, column 4: expected a value"},
      {"[1 2]", "line 1, column 4: expected ',' or ']'"},
      {"[INFO] started]", "line 1, column 2: expected a value"},
      {"[1", "line 1, column 3: expected ',' or ']'"},
      {"{\"a\" 1}", "line 1, column 6: expected ':'"},
      {"{\"a\":1,}", "line 1, column 8: expected a name in quotes"},
      {"{a:1}", "line 1, column 2: expected a name in quotes"},
      {"{\"a\":1 \"b\":2}", "line 1, column 8: expected ',' or '}'"},
      {"\"a", "line 1, column 3: the text ends inside a string"},
      {"\"\\x\"", "line 1, column 3: unknown escape sequence"},
      {"\"\\u12g4\"", "line 1, column 6: expected four hexadecimal digits after \\u"},
      {"\"\\ud800\"", "line 1, column 2: first half of a surrogate pair without the second"},
      {"\"\\ud800\\u0041\"", "line 1, column 2: first half of a surrogate pair without the second"},
      {"\"\\udc00\"", "line 1, column 2: second half of a surrogate pair without the first"},
      {"\"a\nb\"", "line 1, column 3: control character inside a string"},
      {"1 2", "line 1, column 3: unexpected text after the value"},
      {"[1,\n  x]", "line 2, column 3: expected a value"},
      {"[\"\xC3\xA9\", x]", "line 1, column 7: expected a value"},  // columns are characters
      {"/* c */ 1", "line 1, column 1: expected a value"},
      {"{\"a\":1,\"a\":2}", "line 1, column 8: name 'a' appears twice"},
      {"{\"a\":1,\"\\u0061\":2}", "line 1, column 8: name 'a' appears twice"},
      {"\xEF\xBB\xBF[]", "line 1, column 1: expected a value"},
      {"\"\xFC\"", "line 1, column 2: not valid UTF-8"},
  };
  for (const auto& c : cases) EXPECT_EQ(problem(c.text), c.problem) << c.text;
}

TEST(Json, OuterValue) {
  EXPECT_EQ(problem("a,b", JsonOuter::array), "line 1, column 1: expected '['");
  EXPECT_EQ(problem("{\"a\":1}", JsonOuter::array), "line 1, column 1: expected '['");
  EXPECT_EQ(problem(" \n [1]", JsonOuter::object), "line 2, column 2: expected '{'");
  EXPECT_EQ(problem("[1,[2,3]]", JsonOuter::array), "");
  EXPECT_EQ(problem("", JsonOuter::array), "line 1, column 1: expected '['");
}

TEST(Json, Nesting) {
  EXPECT_EQ(problem(std::string(64, '[') + std::string(64, ']')), "");
  EXPECT_EQ(problem(std::string(65, '[') + std::string(65, ']')), "line 1, column 65: nested deeper than 64 levels");
  EXPECT_NE(problem(std::string(1000000, '[')), "");
  std::string objects;
  for (int i = 0; i < 65; ++i) objects += "{\"a\":";
  EXPECT_NE(problem(objects + "1" + std::string(65, '}')), "");
}

TEST(Json, Document) {
  JsonValue value;
  ASSERT_TRUE(parse_json("{\"n\": -1.50, \"s\": \"\\ud83d\\ude00\\u0000\", \"l\": [true, null]}", value).empty());
  ASSERT_EQ(value.kind, JsonValue::Kind::object);
  EXPECT_EQ(value.find("n")->text, "-1.50");
  EXPECT_EQ(value.find("s")->text, std::string("\xF0\x9F\x98\x80\0", 5));
  EXPECT_EQ(value.find("l")->items.size(), 2U);
  EXPECT_TRUE(value.find("l")->items[0].boolean);
  EXPECT_EQ(value.find("x"), nullptr);
}

TEST(Json, QuoteIsRead) {
  std::string all;
  for (int c = 0; c < 128; ++c) all += static_cast<char>(c);
  all += "\xC3\xA9\xF0\x9F\x98\x80";
  JsonValue value;
  ASSERT_TRUE(parse_json(json_quote(all), value).empty());
  EXPECT_EQ(value.text, all);
}

TEST(Json, ValueRules) {
  const auto message = [](ValueType type, const char* value) -> std::string {
    try {
      require_value("l1", type, value);
    } catch (const Error& error) {
      EXPECT_EQ(error.status(), Status::usage);
      return error.what();
    }
    return "";
  };
  EXPECT_EQ(message(ValueType::list, "a,b"), "value of 'l1' is not a list: line 1, column 1: expected '['");
  EXPECT_EQ(message(ValueType::map, "[1]"), "value of 'l1' is not a map: line 1, column 1: expected '{'");
  EXPECT_EQ(message(ValueType::json, "x"), "value of 'l1' is not JSON: line 1, column 1: expected a value");
  EXPECT_EQ(message(ValueType::string, "[draft]"), "");
  EXPECT_EQ(message(ValueType::string, "\xFC"), "value of 'l1' is not valid UTF-8, see byte 1");
}

}  // namespace
}  // namespace vitefa
