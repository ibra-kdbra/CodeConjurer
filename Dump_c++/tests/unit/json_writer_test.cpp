#include "json_writer.h"

#include <gtest/gtest.h>

#include <sstream>

#include "json_reader.h"

namespace abidump {
namespace {

TEST(JsonWriter, NestedValues) {
    std::ostringstream out;
    JsonWriter json(out);
    json.begin_object();
    json.member("text", "a\"b");
    json.member("number", std::int64_t{-5});
    json.member("large number", UINT64_MAX);
    json.member("flag", true);
    json.key("address");
    json.address(UINT64_MAX);
    json.key("nothing");
    json.null();
    json.key("empty list");
    json.begin_array();
    json.end_array();
    json.key("list");
    json.begin_array();
    json.number(std::uint64_t{1});
    json.begin_object();
    json.end_object();
    json.text("x");
    json.end_array();
    json.end_object();

    const test::Json value = test::Json::parse(out.str());
    EXPECT_NE(out.str().find("\"large number\": 18446744073709551615"), std::string::npos) << out.str();
    EXPECT_EQ(value["text"].text, "a\"b");
    EXPECT_EQ(value["number"].number, -5);
    EXPECT_TRUE(value["flag"].boolean);
    EXPECT_EQ(value["address"].text, "0xffffffffffffffff");
    EXPECT_EQ(value["nothing"].kind, test::Json::Kind::null);
    EXPECT_TRUE(value["empty list"].items.empty());
    ASSERT_EQ(value["list"].items.size(), 3u);
    EXPECT_EQ(value["list"][2].text, "x");
}

TEST(JsonReader, RefusesWhatIsNotJson) {  // otherwise the other tests would prove nothing
    for (const char* text : {"", "{", "{}}", "[1,]", "{\"a\":1,\"a\":2}", "\"\x01\"", "\"\xff\"", "\"\\x41\"", "01", "[1 2]", "tru", "'a'"}) {
        EXPECT_THROW(test::Json::parse(text), std::runtime_error) << text;
    }
    EXPECT_EQ(test::Json::parse(" [ 1 , {\"a\" : null} ] ").items.size(), 2u);
}

}  // namespace
}  // namespace abidump
