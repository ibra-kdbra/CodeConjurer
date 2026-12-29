#include "window/options.hpp"

#include <algorithm>

#include "core/number.hpp"
#include "pages/page.hpp"
#include "pages/theme.hpp"

namespace algo {
namespace {

std::string themeNames() {
    std::string text;
    for (const Theme& theme : allThemes()) text += (text.empty() ? "" : ", ") + theme.name;
    return text;
}

std::string pageNames() {
    std::string text;
    for (const std::string& kind : allKinds()) text += (text.empty() ? "" : ", ") + kind;
    return text;
}

bool parseSize(const std::string& text, int& width, int& height) {
    const std::size_t x = text.find('x');
    std::int64_t w = 0;
    std::int64_t h = 0;
    if (x == std::string::npos || parseNumber(text.substr(0, x), w) != NumberState::Good ||
        parseNumber(text.substr(x + 1), h) != NumberState::Good || w < 640 || h < 480 || w > 7680 || h > 4320)
        return false;
    width = static_cast<int>(w);
    height = static_cast<int>(h);
    return true;
}

} // namespace

Options parseOptions(const std::vector<std::string>& arguments) {
    Options options;
    const auto fail = [&](const std::string& message) {
        if (options.error.empty()) options.error = message;
    };
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        std::string name = arguments[i];
        if (name == "-h" || name == "--help") {
            options.help = true;
            continue;
        }
        if (name == "--version") {
            options.version = true;
            continue;
        }
        if (name == "--example") {
            options.example = true;
            continue;
        }
        std::string value;
        const std::size_t equals = name.find('=');
        const bool joined = name.compare(0, 2, "--") == 0 && equals != std::string::npos;
        if (joined) {
            value = name.substr(equals + 1);
            name.resize(equals);
        }
        std::string* target = name == "--page"         ? &options.page
                              : name == "--open"       ? &options.open
                              : name == "--theme"      ? &options.theme
                              : name == "--screenshot" ? &options.screenshot
                                                       : nullptr;
        if (target == nullptr && name != "--size") {
            fail("unknown argument: " + arguments[i]);
            continue;
        }
        if (!joined) {
            if (i + 1 == arguments.size()) {
                fail(name + " needs a value");
                break;
            }
            value = arguments[++i];
        }
        if (value.empty()) fail(name + " needs a value");
        if (target != nullptr) *target = value;
        else if (!parseSize(value, options.width, options.height))
            fail("--size needs a size from 640x480 to 7680x4320, not " + value);
    }
    if (!options.page.empty() && titleOfKind(options.page).empty())
        fail("there is no page " + options.page + "; the pages are " + pageNames());
    if (!options.theme.empty() && findTheme(options.theme) == nullptr)
        fail("there is no theme " + options.theme + "; the themes are " + themeNames());
    return options;
}

std::string usage() {
    return "Usage: algoview [OPTIONS]\n"
           "Draws data structures, operations on binary trees and a puzzle with four wheels.\n"
           "\n"
           "  --page NAME        begin with this page:\n"
           "                     linked-list, stack, ring-queue, heap, search-tree, trie,\n"
           "                     two-stacks, binary-tree or four-wheels\n"
           "  --open FILE        open a file that was saved by this program, a list or a tree\n"
           "  --theme NAME       " +
           themeNames() +
           "\n"
           "  --example          fill the page with its example\n"
           "  --size WxH         size of the window, 1200x800 if it is left out\n"
           "  --screenshot FILE  save a picture of the window as FILE and end; needs no display;\n"
           "                     if the name ends with .svg, only the drawing is saved\n"
           "  -h, --help         show this text\n"
           "  --version          show the version\n"
           "\n"
           "Exit status: 0 good, 2 wrong arguments, 3 a file cannot be read or written.\n"
           "The keys of the window are listed under F1.\n";
}

} // namespace algo
