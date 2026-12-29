// A console for a thermostat:
//
//     inspector            commands from the keyboard or a pipe
//     inspector FILE       commands from a file; the exit status is 1 if one of them failed
#include "inspector.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#include <unistd.h>

struct Thermostat : introspective::Introspective<Thermostat> {
    INTROSPECTIVE_NOTE(introspective::Doc<"the wanted temperature in degrees Celsius">);
    MemDeclReadwrite(target, double) = 20;
    INTROSPECTIVE_NOTE(introspective::Doc<"the measured temperature in degrees Celsius">);
    MemDeclReadonly(current, double) = 18;
    MemDeclReadwrite(room, std::string) = "kitchen";
    MemDeclReadwrite(floor, short) = 1;
    MemDecl(serial, int) = 7;  // not for scripts, so the console does not show it

    INTROSPECTIVE_NOTE(introspective::Doc<"changes the target, by 0.5 degrees if nothing else is given">);
    FnDecl(step, (double by) -> double) { return target += by; }
    FnDecl(step, () -> double) { return target += 0.5; }
    FnDecl(heating, () const -> bool) { return current < target; }
    FnDecl(static clamp, (double v, double low, double high) -> double) { return v < low ? low : v > high ? high : v; }
    FnDecl(reset, () -> void) { target = 20; }
};

bool could_write()
{
    if (std::cout.flush())
        return true;
    std::cerr << "inspector: cannot write the output\n";
    return false;
}

int main(int argument_count, char** arguments)
{
    std::string const first = argument_count > 1 ? arguments[1] : "";
    if (argument_count > 2 || first == "--help" || first == "-h") {
        (argument_count > 2 ? std::cerr : std::cout) << "usage: inspector [FILE]\n"
                                                        "Commands come from the file or from the standard input. "
                                                        "The command `help` explains them.\n";
        return argument_count > 2 ? 2 : 0;
    }

    Thermostat thermostat;
    if (argument_count == 2) {
        std::ifstream file(first);
        std::error_code ignored;
        if (!file.is_open() || std::filesystem::is_directory(first, ignored) || (file.peek(), file.bad())) {
            std::cerr << "inspector: cannot read " << first << '\n';
            return 2;
        }
        int const failures = inspector::run(thermostat, file, std::cout, std::cout, true);
        return failures > 0 || !could_write() ? 1 : 0;
    }
    bool const is_keyboard = isatty(STDIN_FILENO);
    int const failures = inspector::run(thermostat, std::cin, std::cout, std::cout, !is_keyboard);
    return (failures > 0 && !is_keyboard) || !could_write() ? 1 : 0;
}
