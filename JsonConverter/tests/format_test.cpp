// JSON Lines and CSV.

#include "support.hpp"

#include <limits>

using json::ErrorCode;
using json::Value;

namespace {

template <class Action>
void expect_error(ErrorCode code, std::size_t line, std::size_t column, Action action) {
    const std::optional<json::Error> error = test::error_of(action);
    ASSERT_TRUE(error) << "no error instead of " << code;
    EXPECT_EQ(error->code(), code) << error->what();
    ASSERT_TRUE(error->position());
    EXPECT_EQ(error->position()->line, line) << error->what();
    EXPECT_EQ(error->position()->column, column) << error->what();
}

template <class Action>
void expect_path(ErrorCode code, const char* path, Action action) {
    const std::optional<json::Error> error = test::error_of(action);
    ASSERT_TRUE(error) << "no error instead of " << code;
    EXPECT_EQ(error->code(), code) << error->what();
    EXPECT_EQ(error->path(), path) << error->what();
}

json::CsvOptions with_numbers() {
    json::CsvOptions options;
    options.numbers = true;
    return options;
}

}  // namespace

TEST(JsonLines, Read) {
    EXPECT_EQ(json::write(json::read_lines("{\"a\":1}\n[2]\r\n\n  \t\r\n3")), R"([{"a":1},[2],3])");
    EXPECT_EQ(json::write(json::read_lines("")), "[]");
    EXPECT_EQ(json::write(json::read_lines("\n\n")), "[]");
    EXPECT_EQ(json::write(json::read_lines("\xEF\xBB\xBF" "1\n2\n")), "[1,2]");
}

TEST(JsonLines, ErrorsHaveTheNumberOfTheLine) {
    expect_error(ErrorCode::unexpected_character, 4, 4, [] { json::read_lines("1\n\n[2]\n[3 4]\n"); });
    expect_error(ErrorCode::text_after_value, 2, 3, [] { json::read_lines("1\n2 3\n"); });
    expect_error(ErrorCode::unexpected_end, 1, 3, [] { json::read_lines("[1\n,2]\n"); });
    expect_error(ErrorCode::unexpected_character, 2, 1, [] { json::read_lines("1\n\xEF\xBB\xBF" "2\n"); });
    const std::string text = "11\n22\n[x]";
    EXPECT_EQ(test::error_of([&] { json::read_lines(text); })->position()->offset, text.find('x'));
}

TEST(JsonLines, OptionsApplyToEachLine) {
    json::ReadOptions options;
    options.allow_comments = true;
    options.repeated_names = json::RepeatedNames::refuse;
    options.max_depth = 1;
    EXPECT_EQ(json::write(json::read_lines("// numbers\n1 // one\n/* two */ 2\n", options)), "[1,2]");
    expect_error(ErrorCode::repeated_name, 2, 8, [&] { json::read_lines("[1]\n{\"a\":1,\"a\":2}", options); });
    expect_error(ErrorCode::too_deep, 1, 2, [&] { json::read_lines("[[1]]", options); });
    options.max_bytes = 3;
    test::expect_code(ErrorCode::input_too_large, [&] { json::read_lines("1\n2\n", options); });
}

TEST(JsonLines, Write) {
    json::WriteOptions options;
    options.layout = json::Layout::spaces;  // has no effect: a value must not leave its line
    options.sort_names = true;
    EXPECT_EQ(json::write_lines(json::read(R"([{"b":[1,2],"a":"x\ny"},[],null])"), options),
              "{\"a\":\"x\\ny\",\"b\":[1,2]}\n[]\nnull\n");
    EXPECT_EQ(json::write_lines(json::array()), "");
    expect_path(ErrorCode::wrong_kind, "", [] { json::write_lines(json::object()); });
    expect_path(ErrorCode::not_finite, "/1/a", [] {
        json::write_lines(json::array({1, json::object({{"a", std::numeric_limits<double>::infinity()}})}));
    });
}

TEST(JsonLines, RoundTrip) {
    test::Generator generator(31);
    for (int count = 0; count < 300; ++count) {
        Value lines = json::array();
        for (int line = 0; line < 5; ++line) {
            lines.append(generator.value(3));
        }
        ASSERT_TRUE(test::identical(json::read_lines(json::write_lines(lines)), lines));
    }
}

TEST(Csv, Read) {
    EXPECT_EQ(json::write(json::read_csv("name,age\r\nAda,36\r\nAlan,41\r\n")),
              R"([{"name":"Ada","age":"36"},{"name":"Alan","age":"41"}])");
    EXPECT_EQ(json::write(json::read_csv("a,b\n1,\n,2")), R"([{"a":"1","b":""},{"a":"","b":"2"}])");
    EXPECT_EQ(json::write(json::read_csv("a\n\n1\r\n\r\n2\n")), R"([{"a":"1"},{"a":"2"}])");
    EXPECT_EQ(json::write(json::read_csv("a\n\"\"\n")), R"([{"a":""}])");
    EXPECT_EQ(json::write(json::read_csv("")), "[]");
    EXPECT_EQ(json::write(json::read_csv("a,b\n")), "[]");
    EXPECT_EQ(json::write(json::read_csv("\xEF\xBB\xBF" "a\n1")), R"([{"a":"1"}])");
    EXPECT_EQ(json::write(json::read_csv(" a , b\n 1 , 2")), R"([{" a ":" 1 "," b":" 2"}])");
}

TEST(Csv, FieldsInQuotes) {
    EXPECT_EQ(json::write(json::read_csv("a,b\n\"x,y\",\"say \"\"hi\"\"\"\n\"line\r\nbreak\",\"\"\n")),
              R"([{"a":"x,y","b":"say \"hi\""},{"a":"line\r\nbreak","b":""}])");
    EXPECT_EQ(json::write(json::read_csv("\"a,1\",\"b\nc\"\n1,2")), R"([{"a,1":"1","b\nc":"2"}])");
    EXPECT_EQ(json::write(json::read_csv("a\n\"\"\"\"")), R"([{"a":"\""}])");
}

TEST(Csv, Numbers) {
    EXPECT_EQ(json::write(json::read_csv("a\n1\n-2.50\n1e3\n\"4\"\n18446744073709551615", with_numbers())),
              R"([{"a":1},{"a":-2.5},{"a":1000.0},{"a":4},{"a":18446744073709551615}])");
    // Not JSON numbers, or not possible as one.
    const char* const texts[] = {"01", "+1", ".5", "5.", " 1", "1 ", "1 2", "0x10", "1e400", "NaN", "true", "null", "1-2", "-"};
    for (const char* const text : texts) {
        EXPECT_EQ(json::read_csv(std::string("a\n") + text, with_numbers())[0]["a"], text);
    }
    EXPECT_EQ(json::write(json::read_csv("a\n1")), R"([{"a":"1"}])");
}

TEST(Csv, AColumnNameThatLooksLikeAByteOrderMark) {
    const Value table = json::array({json::object({{"\xEF\xBB\xBFz", "\xEF\xBB\xBFy"}, {"\xEF\xBB\xBF", "x"}})});
    const std::string text = json::write_csv(table);
    EXPECT_EQ(text, "\"\xEF\xBB\xBFz\",\xEF\xBB\xBF\r\n\xEF\xBB\xBFy,x\r\n");
    EXPECT_EQ(json::read_csv(text), table);
    EXPECT_EQ(json::read_csv("\xEF\xBB\xBF" + text), table);
}

TEST(Csv, IntegersBeyond64Bits) {
    const std::string table = "a,b\n1,\"\xC3\xBC\"\n2,18446744073709551616";
    EXPECT_EQ(json::write(json::read_csv(table, with_numbers())[1]), R"({"a":2,"b":1.8446744073709552e+19})");
    json::CsvOptions exact = with_numbers();
    exact.huge_integers = json::HugeIntegers::refuse;
    expect_error(ErrorCode::number_out_of_range, 3, 3, [&] { json::read_csv(table, exact); });
    expect_error(ErrorCode::number_out_of_range, 2, 1, [&] { json::read_csv("a\n\"-" + std::string(400, '9') + "\"", exact); });
    EXPECT_EQ(json::write(json::read_csv("a,b,c\n18446744073709551615,-9223372036854775808,1e400", exact)[0]),
              R"({"a":18446744073709551615,"b":-9223372036854775808,"c":"1e400"})");
    exact.numbers = false;
    EXPECT_EQ(json::read_csv(table, exact)[1]["b"], "18446744073709551616");
}

TEST(Csv, WhatIsANumberInJsonIsOneInATable) {
    static const char* const pieces[] = {"0", "1", "9", "10", "-", "+", ".", "e", "E", " ", "x", "00"};
    test::Generator generator(11);
    int numbers = 0;
    for (int count = 0; count < 50000; ++count) {
        std::string field;
        for (std::uint64_t length = 1 + generator.below(6); length > 0; --length) {
            field += pieces[generator.below(std::size(pieces))];
        }
        // The reader of JSON skips spaces, which belong to a field in a table.
        const json::ReadResult number = json::try_read(field);
        const Value value = json::read_csv("a\n" + field, with_numbers())[0]["a"];
        if (number && field.find(' ') == std::string::npos) {
            ASSERT_TRUE(test::identical(value, number.value())) << field;
            ++numbers;
        } else {
            ASSERT_TRUE(test::identical(value, field)) << field;
        }
    }
    EXPECT_GT(numbers, 5000);
}

TEST(Csv, TextsThatAreNoTable) {
    expect_error(ErrorCode::invalid_table, 3, 1, [] { json::read_csv("a,b\n1,2\n1\n"); });
    expect_error(ErrorCode::invalid_table, 2, 1, [] { json::read_csv("a,b\n1,2,3\n"); });
    expect_error(ErrorCode::invalid_table, 2, 3, [] { json::read_csv("a,b\n1,\"2\n3\n"); });
    expect_error(ErrorCode::invalid_table, 2, 4, [] { json::read_csv("a\n\"1\"2\n"); });
    expect_error(ErrorCode::invalid_table, 2, 2, [] { json::read_csv("a\n1\"2\n"); });
    expect_error(ErrorCode::invalid_table, 1, 2, [] { json::read_csv("a\rb"); });
    expect_error(ErrorCode::repeated_name, 1, 1, [] { json::read_csv("a,b,a\n1,2,3"); });
    expect_error(ErrorCode::invalid_utf8, 2, 2, [] { json::read_csv("a\nx\xFF"); });
    // The line in the text, not the number of the record.
    expect_error(ErrorCode::invalid_table, 5, 1, [] { json::read_csv("a,b\n\"1\n1\",2\n\n1\n"); });
}

TEST(Csv, Write) {
    EXPECT_EQ(json::write_csv(json::read(
                  R"([{"name":"Ada","born":1815},{"born":1912.5,"city":"London, UK","name":null},{"ok":true,"city":"a\"b\nc"}])")),
              "name,born,city,ok\r\nAda,1815,,\r\n,1912.5,\"London, UK\",\r\n,,\"a\"\"b\nc\",true\r\n");
    EXPECT_EQ(json::write_csv(json::array()), "");
    EXPECT_EQ(json::write_csv(json::read(R"([{"a,b":1}])")), "\"a,b\"\r\n1\r\n");
    // A line without any character would be lost.
    EXPECT_EQ(json::write_csv(json::read(R"([{"a":null},{"a":""},{},{"a":1}])")), "a\r\n\"\"\r\n\"\"\r\n\"\"\r\n1\r\n");
    EXPECT_EQ(json::write_csv(json::read(R"([{"":1}])")), "\"\"\r\n1\r\n");
}

TEST(Csv, DataThatIsNoTable) {
    expect_path(ErrorCode::wrong_kind, "", [] { json::write_csv(json::object()); });
    expect_path(ErrorCode::wrong_kind, "/1", [] { json::write_csv(json::read(R"([{"a":1},2])")); });
    expect_path(ErrorCode::wrong_kind, "/1/a~1b", [] { json::write_csv(json::read(R"([{"a":1},{"a/b":[1]}])")); });
    expect_path(ErrorCode::wrong_kind, "/0/a", [] { json::write_csv(json::read(R"([{"a":{}}])")); });
    expect_path(ErrorCode::invalid_table, "", [] { json::write_csv(json::read("[{},{}]")); });
    expect_path(ErrorCode::not_finite, "/0/a",
                [] { json::write_csv(json::array({json::object({{"a", std::numeric_limits<double>::infinity()}})})); });
    expect_path(ErrorCode::invalid_utf8, "/0/a", [] { json::write_csv(json::array({json::object({{"a", "\xFF"}})})); });
    test::expect_code(ErrorCode::invalid_utf8, [] { json::write_csv(json::array({json::object({{"\xFF", 1}})})); });
}

TEST(Csv, RoundTripOfStrings) {
    test::Generator generator(77);
    for (int count = 0; count < 500; ++count) {
        Value table = json::array();
        const std::uint64_t columns = 1 + generator.below(4);
        for (std::uint64_t rows = 1 + generator.below(4); rows > 0; --rows) {
            Value row;
            for (std::uint64_t column = 0; column < columns; ++column) {
                row["column \"" + std::to_string(column) + "\","] = generator.string();
            }
            table.append(std::move(row));
        }
        const std::string text = json::write_csv(table);
        ASSERT_EQ(json::read_csv(text), table) << text;
    }
}
