// JSON Pointer (RFC 6901) and merge patch (RFC 7396).

#include "support.hpp"

using json::ErrorCode;
using json::Value;
using test::expect_code;

namespace {

// The code and the path of an error, for comparisons in one line.
template <class Action>
std::string failure(Action action) {
    const std::optional<json::Error> error = test::error_of(action);
    if (!error) {
        return "no error";
    }
    return std::string(json::to_string(error->code())) + " " + error->path().value_or("(no path)");
}

}  // namespace

// The document and the results are the example of RFC 6901, section 5.
TEST(Paths, ExamplesOfTheStandard) {
    const Value document = json::read(R"({
        "foo": ["bar", "baz"], "": 0, "a/b": 1, "c%d": 2, "e^f": 3, "g|h": 4, "i\\j": 5, "k\"l": 6, " ": 7, "m~n": 8
    })");
    EXPECT_EQ(document.at_path(""), document);
    EXPECT_EQ(document.at_path("/foo"), json::array({"bar", "baz"}));
    EXPECT_EQ(document.at_path("/foo/0"), "bar");
    EXPECT_EQ(document.at_path("/"), 0);
    EXPECT_EQ(document.at_path("/a~1b"), 1);
    EXPECT_EQ(document.at_path("/c%d"), 2);
    EXPECT_EQ(document.at_path("/e^f"), 3);
    EXPECT_EQ(document.at_path("/g|h"), 4);
    EXPECT_EQ(document.at_path("/i\\j"), 5);
    EXPECT_EQ(document.at_path("/k\"l"), 6);
    EXPECT_EQ(document.at_path("/ "), 7);
    EXPECT_EQ(document.at_path("/m~0n"), 8);
}

TEST(Paths, EscapesAreDecodedOnce) {
    const Value document = json::object({{"~1", "tilde one"}, {"/", "slash"}, {"~", json::object({{"", 1}})}});
    EXPECT_EQ(document.at_path("/~01"), "tilde one");
    EXPECT_EQ(document.at_path("/~1"), "slash");
    EXPECT_EQ(document.at_path("/~0/"), 1);
    EXPECT_EQ(json::path_part("a/b~c"), "/a~1b~0c");
    EXPECT_EQ(json::path_part(""), "/");
    for (const auto& [name, value] : document.as_object()) {
        EXPECT_EQ(document.at_path(json::path_part(name)), value);
    }
}

TEST(Paths, TextsThatAreNoPath) {
    Value document = json::object({{"a", 1}});
    for (const char* const path : {"a", " /a", "/~", "/~2", "/a~", "/a~/b", "#/a"}) {
        expect_code(ErrorCode::invalid_path, [&] { static_cast<void>(document.at_path(path)); });
        expect_code(ErrorCode::invalid_path, [&] { static_cast<void>(document.find_path(path)); });
        expect_code(ErrorCode::invalid_path, [&] { document.set_path(path, 1); });
        expect_code(ErrorCode::invalid_path, [&] { document.remove_path(path); });
        expect_code(ErrorCode::invalid_path, [&] { static_cast<void>(document.get_or(path, 1)); });
        expect_code(ErrorCode::invalid_path, [&] { static_cast<void>(document.try_get<int>(path)); });
    }
}

TEST(Paths, ErrorsNameThePartThatFailed) {
    const Value document = json::read(R"({"user":{"tags":["a","b"],"born":1815}})");
    const auto at = [&document](const char* path) {
        return failure([&] { static_cast<void>(document.at_path(path)); });
    };
    EXPECT_EQ(at("/usr/tags/0"), "no_such_member /usr");
    EXPECT_EQ(at("/user/tag/0"), "no_such_member /user/tag");
    EXPECT_EQ(at("/user/tags/2/x"), "no_such_item /user/tags/2");
    EXPECT_EQ(at("/user/tags/-"), "no_such_item /user/tags/-");
    EXPECT_EQ(at("/user/born/x/y"), "wrong_kind /user/born");
    EXPECT_EQ(at("/user/a~1b/c"), "no_such_member /user/a~1b");
    for (const char* const index : {"00", "01", "-1", "+1", "1.0", "1e0", " 1", "a", "", "0x0", "\xD9\xA1"}) {
        const std::string path = std::string("/user/tags/") + index;
        EXPECT_EQ(at(path.c_str()), "no_such_item " + path);
        EXPECT_EQ(document.find_path(path), nullptr);
    }
    EXPECT_EQ(at("/user/tags/18446744073709551616"), "no_such_item /user/tags/18446744073709551616");
    EXPECT_EQ(at("/user/tags/18446744073709551617"), "no_such_item /user/tags/18446744073709551617");
    EXPECT_STREQ(test::error_of([&] { static_cast<void>(document.at_path("/user/tags/2")); })->what(),
                 "/user/tags/2: no such item in an array of 2");
    EXPECT_STREQ(test::error_of([&] { static_cast<void>(document.at_path("/user/tags/01")); })->what(),
                 "/user/tags/01: \"01\" is not an index of an array");
}

TEST(Paths, FindGivesNothing) {
    Value document = json::read(R"({"a":[{"b":1}]})");
    EXPECT_EQ(*document.find_path("/a/0/b"), 1);
    EXPECT_EQ(document.find_path(""), &document);
    for (const char* const path : {"/b", "/a/1", "/a/0/c", "/a/0/b/c", "/a/-", "/a/00"}) {
        EXPECT_EQ(document.find_path(path), nullptr) << path;
    }
    *document.find_path("/a/0/b") = 2;
    document.at_path("/a/0/b") = document.at_path("/a/0/b").as<int>() + 1;
    EXPECT_EQ(json::write(document), R"({"a":[{"b":3}]})");
}

TEST(Paths, GetAsAType) {
    const Value document = json::read(R"({"port":8080,"host":"example","ratio":2,"none":null})");
    EXPECT_EQ(document.get<int>("/port"), 8080);
    EXPECT_EQ(document.get<std::string>("/host"), "example");
    EXPECT_EQ(document.get<double>("/ratio"), 2.0);
    EXPECT_EQ(document.get_or("/port", 1), 8080);
    EXPECT_EQ(document.get_or("/timeout", 30), 30);
    EXPECT_EQ(document.get_or("/host", 30), 30);
    EXPECT_EQ(document.get_or("/none", 30), 30);
    EXPECT_EQ(document.get_or("/name", "unnamed"), "unnamed");
    EXPECT_EQ(document.try_get<int>("/port"), 8080);
    EXPECT_EQ(document.try_get<std::uint8_t>("/port"), std::nullopt);
    EXPECT_EQ(document.try_get<int>("/timeout"), std::nullopt);
    EXPECT_EQ(failure([&] { static_cast<void>(document.get<std::uint8_t>("/port")); }), "does_not_fit /port");
    EXPECT_EQ(failure([&] { static_cast<void>(document.get<int>("/timeout")); }), "no_such_member /timeout");
}

TEST(Paths, Set) {
    Value document = json::read(R"({"a":{"b":1},"list":[1,2]})");
    document.set_path("/a/b", 2);
    document.set_path("/a/c", "new");
    document.set_path("/list/0", 10);
    document.set_path("/list/-", json::array());
    document.set_path("/list/2/-", 3);
    document.set_path("/x~1y", nullptr);
    EXPECT_EQ(json::write(document), R"({"a":{"b":2,"c":"new"},"list":[10,2,[3]],"x/y":null})");
    EXPECT_EQ(document.set_path("/a", 5), 5);

    const Value before = document;
    EXPECT_EQ(failure([&] { document.set_path("/list/3", 0); }), "no_such_item /list/3");
    EXPECT_EQ(failure([&] { document.set_path("/list/01", 0); }), "no_such_item /list/01");
    EXPECT_EQ(failure([&] { document.set_path("/list/-/x", 0); }), "no_such_item /list/-");
    EXPECT_EQ(failure([&] { document.set_path("/none/x", 0); }), "no_such_member /none");
    EXPECT_EQ(failure([&] { document.set_path("/a/x", 0); }), "wrong_kind /a");
    EXPECT_EQ(failure([&] { document.set_path("/a/-", 0); }), "wrong_kind /a");
    EXPECT_EQ(document, before);

    document.set_path("/list", document.at_path("/list/0"));
    EXPECT_EQ(document.at("list"), 10);
    document.set_path("", document.at_path("/a"));
    EXPECT_EQ(document, 5);
    // "-" is a name like others in an object.
    Value object = json::object();
    object.set_path("/-", 1);
    EXPECT_EQ(json::write(object), R"({"-":1})");
}

TEST(Paths, Remove) {
    Value document = json::read(R"({"a":{"b":1,"c":2},"list":[1,2,3]})");
    EXPECT_EQ(document.remove_path("/a/b"), 1);
    EXPECT_EQ(document.remove_path("/list/1"), 2);
    EXPECT_EQ(json::write(document), R"({"a":{"c":2},"list":[1,3]})");
    EXPECT_EQ(failure([&] { document.remove_path("/a/b"); }), "no_such_member /a/b");
    EXPECT_EQ(failure([&] { document.remove_path("/list/2"); }), "no_such_item /list/2");
    EXPECT_EQ(failure([&] { document.remove_path("/list/-"); }), "no_such_item /list/-");
    EXPECT_EQ(failure([&] { document.remove_path("/a/c/d"); }), "wrong_kind /a/c");
    EXPECT_EQ(json::write(document), R"({"a":{"c":2},"list":[1,3]})");
    EXPECT_EQ(json::write(document.remove_path("")), R"({"a":{"c":2},"list":[1,3]})");
    EXPECT_TRUE(document.is_null());
}

// The table of RFC 7396, appendix A.
TEST(MergePatch, ExamplesOfTheStandard) {
    const char* const cases[][3] = {
        {R"({"a":"b"})", R"({"a":"c"})", R"({"a":"c"})"},
        {R"({"a":"b"})", R"({"b":"c"})", R"({"a":"b","b":"c"})"},
        {R"({"a":"b"})", R"({"a":null})", "{}"},
        {R"({"a":"b","b":"c"})", R"({"a":null})", R"({"b":"c"})"},
        {R"({"a":["b"]})", R"({"a":"c"})", R"({"a":"c"})"},
        {R"({"a":"c"})", R"({"a":["b"]})", R"({"a":["b"]})"},
        {R"({"a":{"b":"c"}})", R"({"a":{"b":"d","c":null}})", R"({"a":{"b":"d"}})"},
        {R"({"a":[{"b":"c"}]})", R"({"a":[1]})", R"({"a":[1]})"},
        {R"(["a","b"])", R"(["c","d"])", R"(["c","d"])"},
        {R"({"a":"b"})", R"(["c"])", R"(["c"])"},
        {R"({"a":"foo"})", "null", "null"},
        {R"({"a":"foo"})", R"("bar")", R"("bar")"},
        {R"({"e":null})", R"({"a":1})", R"({"e":null,"a":1})"},
        {"[1,2]", R"({"a":"b","c":null})", R"({"a":"b"})"},
        {"{}", R"({"a":{"bb":{"ccc":null}}})", R"({"a":{"bb":{}}})"},
    };
    for (const auto& [target, patch, result] : cases) {
        Value value = json::read(target);
        json::merge_patch(value, json::read(patch));
        EXPECT_EQ(json::write(value), result) << target << " with " << patch;
    }
}

TEST(MergePatch, APartOfTheTargetAsPatch) {
    Value value = json::read(R"({"a":1,"patch":{"a":2,"patch":null}})");
    json::merge_patch(value, value["patch"]);
    EXPECT_EQ(json::write(value), R"({"a":2})");
    json::merge_patch(value, value);
    EXPECT_EQ(json::write(value), R"({"a":2})");
}
