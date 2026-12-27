#include "options.h"

#include "environment.h"
#include "leaderboard.h"
#include "simulate.h"

#include <ostream>

namespace snake {

namespace {

std::optional<std::uint64_t> whole_number(const std::string& text, std::uint64_t limit)
{
    if (text.empty() || text.find_first_not_of("0123456789") != std::string::npos)
        return std::nullopt;
    std::uint64_t number = 0;
    for (const char digit : text) {
        const auto value = static_cast<std::uint64_t>(digit - '0');
        if (number > (limit - value) / 10)
            return std::nullopt;
        number = number * 10 + value;
    }
    return number;
}

std::optional<Field> field_size(const std::string& text)
{
    const std::size_t sign = text.find_first_of("xX");
    if (sign == std::string::npos)
        return std::nullopt;
    const auto width = whole_number(text.substr(0, sign), Field::largest);
    const auto height = whole_number(text.substr(sign + 1), Field::largest);
    if (!width || !height || *width < Field::smallest || *height < Field::smallest)
        return std::nullopt;
    Field field;
    field.width = static_cast<int>(*width);
    field.height = static_cast<int>(*height);
    return field;
}

std::string login_name()
{
    for (const char* variable : {"LOGNAME", "USER", "USERNAME"})
        if (const auto name = environment(variable))
            return *name;
    return {};
}

} // namespace

void print_help(std::ostream& output)
{
    output << "snake - a snake game in a window\n"
              "\n"
              "Usage: snake [options]\n"
              "\n"
              "  --size WxH        cells of the field, 5x5 to 200x200\n"
              "  --speed N         steps per second, 1 to 60\n"
              "  --wrap            open edges: the snake comes back on the other side\n"
              "  --mute            no sound\n"
              "  --name NAME       name in the leaderboard\n"
              "  --seed N          start of the random places of the food\n"
              "  --simulate STEPS  play without a window and print the end; each character is\n"
              "                    one step: u d l r turn, a \".\" goes on\n"
              "  --help, --version\n"
              "\n"
              "In the game: arrow keys or W A S D turn, P or space pauses, Escape opens a menu.\n"
              "Without an option the settings of the menu are used.\n"
              "\n"
              "Status: 0 success, 1 no display or a file could not be written, 2 wrong use.\n";
}

std::optional<Options> read_options(const std::vector<std::string>& arguments, std::ostream& errors)
{
    Options options;
    options.name = clean_name(login_name());
    const auto wrong = [&](const std::string& text) {
        errors << "snake: " << text << "\nTry: snake --help\n";
        return std::nullopt;
    };

    for (std::size_t i = 0; i < arguments.size(); ++i) {
        std::string option = arguments[i];
        if (option == "--help") {
            options.help = true;
            continue;
        }
        if (option == "--version") {
            options.version = true;
            continue;
        }
        if (option == "--wrap") {
            options.open_edges = true;
            continue;
        }
        if (option == "--mute") {
            options.mute = true;
            continue;
        }
        std::string value;
        const std::size_t sign = option.find('=');
        const std::string name = option.substr(0, sign);
        if (name != "--size" && name != "--speed" && name != "--seed" && name != "--name" && name != "--simulate")
            return wrong("unknown argument \"" + option + "\"");
        if (sign != std::string::npos)
            value = option.substr(sign + 1);
        else if (i + 1 < arguments.size())
            value = arguments[++i];
        else
            return wrong(name + " needs a value");

        if (name == "--size") {
            options.field = field_size(value);
            if (!options.field)
                return wrong("--size needs a size from 5x5 to 200x200, not \"" + value + "\"");
        } else if (name == "--speed") {
            const auto speed = whole_number(value, fastest_speed);
            if (!speed || *speed == 0)
                return wrong("--speed needs a number from 1 to 60, not \"" + value + "\"");
            options.steps_per_second = static_cast<int>(*speed);
        } else if (name == "--seed") {
            options.seed = whole_number(value, UINT64_MAX);
            if (!options.seed)
                return wrong("--seed needs a number from 0 to 18446744073709551615, not \"" + value + "\"");
        } else if (name == "--name") {
            options.name = clean_name(value);
        } else {
            const std::size_t strange = value.find_first_not_of(simulation_keys);
            if (strange != std::string::npos)
                return wrong("character " + std::to_string(strange + 1) + " of the steps is none of u d l r .");
            options.simulate = value;
        }
    }
    return options;
}

} // namespace snake
