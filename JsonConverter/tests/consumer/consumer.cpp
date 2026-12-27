#include <jsonconverter/json.hpp>

#include <iostream>
#include <sstream>

namespace json = jsonconverter;

// Uses something from every header, so that everything the interface needs must be exported.
int main() {
    json::Value user = json::object({{"name", "Ada"}, {"born", 1815}, {"tags", json::array({"math"})}});
    user["address"]["city"] = "London";
    user["tags"].append("engines");
    user.set_path("/tags/-", 1.5);

    json::WriteOptions options;
    options.sort_names = true;
    std::ostringstream stream;
    json::write(stream, user, options);
    stream << '\n' << user["tags"] << '\n';

    // An exception that crosses the border of the library must keep its type.
    try {
        json::read("[1,");
        return 1;
    } catch (const json::Error& error) {
        stream << error.what() << '\n' << json::to_string(error.code()) << '\n';
    }
    if (json::try_read("{").ok() || json::read(json::write(user)) != user || user.get_or("/born", 0) != 1815) {
        return 2;
    }
    json::Object large;
    for (int number = 0; number < 100; ++number) {
        large.set(std::to_string(number), number);
    }
    large.erase_if([](const json::Member& member) { return member.value().as<int>() != 7; });
    json::merge_patch(user, large);
    stream << json::first_difference(user, json::object()).value_or("none") << ' ' << json::to_string(user["7"].kind()) << '\n';
    stream << json::write_lines(json::read_csv("a\n1\n"));
    if (json::try_read_file("does-not-exist").ok() || json::printable("\n") != "\\u000a") {
        return 3;
    }
    stream << json::version() << '\n';
    std::cout << stream.str();
    return std::cout.good() ? 0 : 4;
}
