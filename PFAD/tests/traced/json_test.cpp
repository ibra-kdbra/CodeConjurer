// Every line of a JSON report is accepted by a strict reader and says the same as the text.
#include "support/json.h"
#include "support/traced.h"

#include <algorithm>

using namespace testing_support;

namespace {

const char* const source = R"(#include <csignal>
#include <cmath>
#include <string>
#include <thread>
#include <vector>
struct Node { int id; Node* next; };
struct Base { int same; };
struct Item : Base { int same; struct { int a; }; struct { int b; }; double ratio; };
enum class Kind { food };
void numbers(char c, long big, unsigned long huge, long exact, __int128 wide, double d, double nan, float f, long double l, bool b, Kind k) {}
void texts(const char* plain, const char* special, const char* invalid, const char* null, const char* wild, const char* many) {}
void classes(const Item& item, Node* node, int (&matrix)[2][2], const std::vector<int>& list, int (*function)(int), void* p) {}
int back(int n) { return n; }
std::string name() { return "a\"b"; }
void nothing() {}
int main() {
    numbers('\n', 9007199254740993, ~0ul, -9007199254740991, (__int128)1 << 100, 0.1, NAN, 1.5f, 2.5L, true, Kind::food);
    texts("abc", "\"\\\n\t\x01\x7f/\u20ac\U0001f600\u2028", "a\xff\n", nullptr, (const char*)16, "0123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890");
    Item item{};
    item.ratio = 3;
    Node b{2, nullptr}, a{1, &b};
    int matrix[2][2] = {{1, 2}, {3, 4}};
    classes(item, &a, matrix, std::vector<int>(20, 7), back, &a);
    back(3);
    name();
    std::thread(nothing).join();
    std::raise(SIGSEGV);
}
)";

class JsonReport : public ::testing::Test {
protected:
    void SetUp() override {
        REQUIRE_TRACING();
        workspace.write("test.cpp", source);
        ASSERT_TRUE(compile(workspace, "test.cpp", "program", {"-g", "-O0", "-pthread"}));
        const RunResult result =
            calltrace(workspace, {"--json", "-r", "--file", "test.cpp", "--nesting", "4", "./program"});
        expectClean(result);
        EXPECT_EQ(result.status, 139);
        for (const std::string& line : lines(result.err)) {
            SCOPED_TRACE(line);
            ASSERT_NO_THROW(events.push_back(parseJson(line)));
        }
    }
    const Json& find(const std::string& event, const std::string& function) const {
        for (const Json& item : events)
            if (item["event"].text == event && item["function"].text == function) return item;
        ADD_FAILURE() << "no " << event << " of " << function;
        return events.front();
    }
    static Json argument(const Json& call, const std::string& name) {
        for (const Json& item : call["args"].elements)
            if (item["name"].text == name) return item["value"];
        ADD_FAILURE() << "no argument " << name;
        return {};
    }

    void numbers() const;
    void texts() const;
    void classes() const;
    void otherEvents() const;

    Workspace workspace;
    std::vector<Json> events;
};

// One test, because compiling the program takes most of the time.
TEST_F(JsonReport, SaysTheSameAsTheText) {
    numbers();
    texts();
    classes();
    otherEvents();
}

void JsonReport::numbers() const {
    const Json& call = find("call", "numbers");
    EXPECT_EQ(call["file"].text, "test.cpp");
    EXPECT_EQ(call["line"].text, "10");
    EXPECT_EQ(call["depth"].text, "1");
    EXPECT_EQ(call["pid"].text, call["tid"].text);
    const auto expect = [&](const std::string& name, Json::Kind kind, const std::string& text) {
        const Json value = argument(call, name);
        EXPECT_EQ(value.kind, kind) << name;
        EXPECT_EQ(value.text, text) << name;
    };
    expect("c", Json::Kind::Number, "10");
    expect("big", Json::Kind::String, "9007199254740993");
    expect("huge", Json::Kind::String, "18446744073709551615");
    expect("exact", Json::Kind::Number, "-9007199254740991");
    expect("wide", Json::Kind::String, "1267650600228229401496703205376");
    expect("d", Json::Kind::Number, "0.1");
    expect("nan", Json::Kind::String, "nan");
    expect("f", Json::Kind::Number, "1.5");
    expect("l", Json::Kind::Number, "2.5");
    expect("b", Json::Kind::True, "");
    expect("k", Json::Kind::String, "Kind::food");
    EXPECT_EQ(call["args"].elements[4]["type"].text, "__int128");
}

void JsonReport::texts() const {
    const Json& call = find("call", "texts");
    EXPECT_EQ(argument(call, "plain").text, "abc");
    EXPECT_EQ(argument(call, "special").text, "\"\\\n\t\x01\x7f/\u20ac\U0001f600\u2028");
    EXPECT_EQ(argument(call, "invalid")["hex"].text, "61ff0a");
    EXPECT_EQ(argument(call, "null").kind, Json::Kind::Null);
    EXPECT_EQ(argument(call, "wild")["address"].text, "0x10");
    EXPECT_EQ(argument(call, "wild")["readable"].kind, Json::Kind::False);
    EXPECT_EQ(argument(call, "many")["text"].text.size(), 80u);
    EXPECT_EQ(argument(call, "many")["truncated"].kind, Json::Kind::True);
}

void JsonReport::classes() const {
    const Json& call = find("call", "classes");
    const Json item = argument(call, "item");
    EXPECT_EQ(item["Base"]["same"].text, "0");
    EXPECT_EQ(item["same"].text, "0");
    EXPECT_EQ(item["(anonymous)"]["a"].text, "0");
    EXPECT_EQ(item["(anonymous)#2"]["b"].text, "0");
    EXPECT_EQ(item["ratio"].text, "3");
    const Json node = argument(call, "node");
    EXPECT_EQ(node["value"]["id"].text, "1");
    EXPECT_EQ(node["value"]["next"]["value"]["id"].text, "2");
    EXPECT_EQ(node["value"]["next"]["value"]["next"].kind, Json::Kind::Null);
    EXPECT_EQ(argument(call, "matrix").elements.at(1).elements.at(0).text, "3");
    const Json list = argument(call, "list");
    EXPECT_EQ(list["size"].text, "20");
    EXPECT_EQ(list["elements"].elements.size(), 8u);
    EXPECT_EQ(argument(call, "function")["function"].text, "back");
    EXPECT_EQ(argument(call, "p")["address"].text, argument(call, "node")["address"].text);
}

void JsonReport::otherEvents() const {
    const Json& number = find("return", "back");
    EXPECT_EQ(number["type"].text, "int");
    EXPECT_EQ(number["value"].text, "3");
    EXPECT_EQ(find("return", "name")["value"].text, "a\"b");
    const Json& nothing = find("return", "nothing");
    EXPECT_EQ(nothing["type"].text, "void");
    EXPECT_EQ(nothing.members.count("value"), 0u);
    EXPECT_NE(nothing["tid"].text, nothing["pid"].text);
    const Json& last = events.back();
    EXPECT_EQ(last["event"].text, "signal");
    EXPECT_EQ(last["number"].text, "11");
    EXPECT_EQ(last["signal"].text, "SIGSEGV");
}

TEST(JsonEnd, NormalExit) {
    REQUIRE_TRACING();
    Workspace workspace;
    workspace.write("end.cpp", "int main() { return 3; }\n");
    ASSERT_TRUE(compile(workspace, "end.cpp", "end"));
    const RunResult result = calltrace(workspace, {"--json", "./end"});
    const auto all = lines(result.err);
    ASSERT_EQ(all.size(), 2u);
    const Json end = parseJson(all[1]);
    EXPECT_EQ(end["event"].text, "exit");
    EXPECT_EQ(end["status"].text, "3");
}

TEST(StrictReader, RefusesWhatIsNotJson) {
    for (const char* text : {"", "{", "[1,]", "{\"a\":1,}", "01", "1.", ".5", "+1", "nan", "'a'", "\"\t\"", "\"\\x\"",
                             "\"\\ud800\"", "\"\xff\"", "{\"a\":1,\"a\":2}", "1 2", "{a:1}", "tru"})
        EXPECT_THROW(parseJson(text), std::runtime_error) << text;
    EXPECT_NO_THROW(parseJson(" { \"a\" : [ -0.5e+3 , null , true , \"\\u00e4\" ] } "));
}

}  // namespace
