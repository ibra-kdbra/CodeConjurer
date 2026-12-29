#include "core/options.hpp"

#include <string_view>

#include "core/lines.hpp"

namespace marble {
namespace {

int wholeBetween(std::string_view option, std::string_view text, int low, int high) {
    const auto value = readWhole(text);
    if (!value || *value < low || *value > high) {
        throw UsageError(std::string(option) + " needs a whole number from " + std::to_string(low) + " to " + std::to_string(high) +
                         ", not '" + std::string(text) + "'");
    }
    return static_cast<int>(*value);
}

}  // namespace

Options readOptions(int count, const char* const* words) {
    Options options;
    for (int i = 1; i < count; ++i) {
        const std::string option = words[i];
        const auto argument = [&]() -> std::string {
            if (i + 1 >= count) throw UsageError(option + " needs an argument");
            const std::string text = words[++i];
            if (text.empty()) throw UsageError(option + " needs an argument that is not empty");
            return text;
        };
        if (option == "--level") {
            options.level = wholeBetween(option, argument(), 1, 200);
        } else if (option == "--level-file") {
            options.levelFile = argument();
        } else if (option == "--practice") {
            options.practice = true;
        } else if (option == "--size") {
            const std::string text = argument();
            const std::size_t cross = text.find('x');
            if (cross == std::string::npos) throw UsageError("--size needs WIDTHxHEIGHT, for example 1280x720, not '" + text + "'");
            options.width = wholeBetween("the width in --size", std::string_view(text).substr(0, cross), 16, 16384);
            options.height = wholeBetween("the height in --size", std::string_view(text).substr(cross + 1), 16, 16384);
        } else if (option == "--fullscreen") {
            options.fullScreen = true;
        } else if (option == "--scale") {
            options.scale = wholeBetween(option, argument(), 25, 200);
        } else if (option == "--mute") {
            options.mute = true;
        } else if (option == "--data") {
            options.data = argument();
        } else if (option == "--record") {
            options.record = argument();
        } else if (option == "--replay") {
            options.replay = argument();
        } else if (option == "--headless") {
            options.headless = true;
        } else if (option == "--render") {
            options.render = argument();
        } else if (option == "--time") {
            const std::string text = argument();
            options.time = readReal(text);
            if (!options.time || *options.time < 0 || *options.time > 6000) {
                throw UsageError("--time needs seconds from 0 to 6000, not '" + text + "'");
            }
        } else if (option == "--list-levels") {
            options.listLevels = true;
        } else if (option == "--check") {
            options.check = true;
        } else if (option == "--runs") {
            options.runs = argument();
        } else if (option == "--help" || option == "-h") {
            options.help = true;
        } else if (option == "--version") {
            options.version = true;
        } else {
            throw UsageError("unknown option '" + option + "'");
        }
    }

    if (options.level && !options.levelFile.empty()) {
        throw UsageError("--level and --level-file exclude each other");
    }
    if (options.headless && options.replay.empty() && options.render.empty() && !options.check && !options.listLevels) {
        throw UsageError("--headless needs --replay or --render");
    }
    if (options.time && options.render.empty()) {
        throw UsageError("--time needs --render");
    }
    if (!options.render.empty() && !options.level && options.levelFile.empty() && options.replay.empty()) {
        throw UsageError("--render needs --level, --level-file or --replay");
    }
    if (!options.runs.empty() && !options.check) {
        throw UsageError("--runs needs --check");
    }
    if (!options.record.empty() && (options.headless || !options.render.empty() || options.check || options.listLevels)) {
        throw UsageError("--record needs the window of the game");
    }
    return options;
}

std::string helpText() {
    return "MarbleMarcher - roll a glass marble over a fractal to the flag\n"
           "\n"
           "usage: MarbleMarcher [options]\n"
           "\n"
           "  --level N            start level N at once (it must be unlocked, or use --practice)\n"
           "  --level-file FILE    play a level from a text file; no record is saved\n"
           "  --practice           all levels are unlocked, nothing is saved\n"
           "  --size WxH           size of the window or of the picture for --render\n"
           "  --fullscreen         fill the screen\n"
           "  --scale P            picture resolution in percent of the window, 25 to 200\n"
           "  --mute               no sound for this run\n"
           "  --data DIR           folder for records and settings\n"
           "  --record FILE        write the last attempt to a replay file\n"
           "  --replay FILE        watch a replay\n"
           "  --headless           no window and no sound; needs --replay or --render\n"
           "  --render FILE.ppm    draw one picture without a window; with --level N or --replay FILE\n"
           "  --time T             moment of that picture in seconds after GO\n"
           "  --list-levels        table of the levels\n"
           "  --check              test all levels, or the one of --level or --level-file\n"
           "  --runs DIR           for --check: folder with level-01.replay, level-02.replay ...\n"
           "  --help, --version\n"
           "\n"
           "exit status: 0 normal end, 1 cannot go on or a check has failed, 2 wrong use or unusable file\n";
}

}  // namespace marble
