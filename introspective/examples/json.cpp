// Settings of a program as JSON:
//
//     json          prints the settings that are built in
//     json FILE     reads the settings from a file and prints all of them
#include "json.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>

struct Sensor : introspective::Introspective<Sensor> {
    MemDecl(name, std::string);
    MemDecl(offset, double) = 0;
};

struct Settings : introspective::Introspective<Settings> {
    MemDecl(room, std::string) = "kitchen";
    MemDecl(target, double) = 20.5;
    MemDecl(sensors, std::vector<Sensor>) = {Sensor(), Sensor()};
    MemDecl(password, std::optional<std::string>);

    Settings()
    {
        sensors[0].name = "window";
        sensors[1].name = "door";
        sensors[1].offset = -0.25;
    }
};

int main(int argument_count, char** arguments)
{
    std::string const first = argument_count > 1 ? arguments[1] : "";
    if (argument_count > 2 || first == "--help" || first == "-h") {
        (argument_count > 2 ? std::cerr : std::cout) << "usage: json [FILE]\n";
        return argument_count > 2 ? 2 : 0;
    }
    Settings settings;
    if (argument_count == 2) {
        std::ifstream file(first, std::ios::binary);
        std::error_code ignored;
        if (!file.is_open() || std::filesystem::is_directory(first, ignored) || (file.peek(), file.bad())) {
            std::cerr << "json: cannot read " << first << '\n';
            return 2;
        }
        std::string const text{std::istreambuf_iterator<char>(file), {}};
        try {
            json::read(text, settings);
        } catch (json::Error const& error) {
            std::cerr << first << ": " << error.what() << '\n';
            return 1;
        }
    }
    std::cout << json::write(settings) << std::endl;
    if (!std::cout) {
        std::cerr << "json: cannot write the output\n";
        return 1;
    }
}
