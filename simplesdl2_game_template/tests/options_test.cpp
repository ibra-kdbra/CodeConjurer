// The command line.
#include "options.hpp"

#include <initializer_list>
#include <vector>

#include "check.hpp"

using namespace muster;

namespace {

Options read(std::initializer_list<const char*> arguments) {
    std::vector<const char*> argv{"game"};
    argv.insert(argv.end(), arguments);
    return readOptions(static_cast<int>(argv.size()), argv.data());
}
bool isWrong(std::initializer_list<const char*> arguments) {
    try {
        read(arguments);
    } catch (const std::invalid_argument& error) {
        return *error.what() != '\0';
    }
    return false;
}

}  // namespace

TEST(options_are_read) {
    const Options none = read({});
    CHECK(!none.map && !none.script && none.units == 0 && none.seed == 1 && !none.sizeIsGiven && !none.dragUnits && !none.headless);
    CHECK(none.width == 1000 && none.height == 1000 && none.world.width == 1000 && none.world.height == 1000);
    const Options all = read({"--map", "a.map", "--units", "12", "--seed=77", "--size", "640x480", "--world=3000.5x200", "--drag-units", "--script", "b", "--headless"});
    CHECK(all.map == "a.map" && all.script == "b" && all.units == 12 && all.seed == 77 && all.dragUnits && all.headless);
    CHECK(all.sizeIsGiven && all.width == 640 && all.height == 480 && all.world.width == 3000.5 && all.world.height == 200);
    CHECK(read({"--help"}).help && read({"--version"}).version);
    CHECK(helpText("game").find("--world") != std::string::npos);
}

TEST(wrong_options) {
    CHECK(isWrong({"--fast"}));
    CHECK(isWrong({"-h5"}));
    CHECK(isWrong({"a.map"}));
    CHECK(isWrong({""}));
    CHECK(isWrong({"--map"}));
    CHECK(isWrong({"--headless"}));
    CHECK(isWrong({"--headless=yes", "--script", "b"}));
    CHECK(isWrong({"--units", "2001"}));
    CHECK(isWrong({"--units", "-1"}));
    CHECK(isWrong({"--units", "5.5"}));
    CHECK(isWrong({"--units", "99999999999999999999"}));
    CHECK(isWrong({"--units="}));
    CHECK(isWrong({"--seed", "x"}));
    CHECK(isWrong({"--size", "1000"}));
    CHECK(isWrong({"--size", "50x500"}));
    CHECK(isWrong({"--size", "1000x"}));
    CHECK(isWrong({"--size", "1000x800x3"}));
    CHECK(isWrong({"--size", "1000x9000"}));
    CHECK(isWrong({"--world", "99x500"}));
    CHECK(isWrong({"--world", "500x20001"}));
    CHECK(isWrong({"--world", "nanx500"}));
}

int main(int argc, char** argv) { return check::main(argc, argv); }
