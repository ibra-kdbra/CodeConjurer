#include "script.hpp"

#include <sys/stat.h>

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>

namespace muster {
namespace {

using Words = std::vector<std::string>;
using std::invalid_argument;

constexpr int mostSteps = 100'000'000;
constexpr double usualRest = 600;       // seconds
constexpr double longestRest = 1'000'000;
constexpr double usualTolerance = 0.01;

double number(const std::string& word) {
    const auto value = readNumber(word);
    if (!value) throw invalid_argument("not a number: '" + word + "'");
    return *value;
}

int whole(const std::string& word, int smallest, int largest, const char* what) {
    const auto value = readInteger(word, smallest, largest);
    if (!value) throw invalid_argument(std::string(what) + " must be a whole number from " + std::to_string(smallest) + " to " + std::to_string(largest) + ", not '" + word + "'");
    return *value;
}

UnitId unitNumber(const std::string& word) { return whole(word, 1, 2'000'000'000, "the number of a unit"); }

// One command can mean several inputs: "key Ctrl+A" is four of them.
std::vector<Input> inputsOf(const Words& words) {
    if (words[0] == "focus") {
        if (words.size() != 2 || words[1] != "lost") throw invalid_argument("expected: focus lost");
        return {Input::focusLost()};
    }
    if (words[0] == "mouse") {
        const auto place = [&](std::size_t i) { return Point{number(words[i]), number(words[i + 1])}; };
        if (words.size() == 4 && words[1] == "move") return {Input::move(place(2))};
        if (words.size() == 5 && words[1] == "wheel") return {Input::wheel(number(words[2]), place(3))};
        if (words.size() == 5 && (words[1] == "down" || words[1] == "up")) {
            Button button = Button::Left;
            if (words[2] == "middle") button = Button::Middle;
            else if (words[2] == "right") button = Button::Right;
            else if (words[2] != "left") throw invalid_argument("unknown button '" + words[2] + "' (possible are left, middle, right)");
            return {words[1] == "down" ? Input::down(button, place(3)) : Input::up(button, place(3))};
        }
        throw invalid_argument("expected: mouse move X Y, mouse wheel TURNS X Y or mouse down|up left|middle|right X Y");
    }
    const bool down = words.size() == 3 && words[1] == "down";
    const bool up = words.size() == 3 && words[1] == "up";
    if (words.size() != 2 && !down && !up) throw invalid_argument("expected: key NAME, key down NAME or key up NAME");
    std::vector<Key> keys;
    std::string rest = words.back();
    while (true) {
        const std::size_t plus = rest.find('+');
        const std::string name = rest.substr(0, plus);
        const auto key = keyNamed(name);
        if (!key) throw invalid_argument("unknown key '" + name + "'");
        keys.push_back(*key);
        if (plus == std::string::npos) break;
        rest = rest.substr(plus + 1);
    }
    std::vector<Input> inputs;
    if (!up)
        for (const Key key : keys) inputs.push_back(Input::press(key));
    if (!down)
        for (auto key = keys.rbegin(); key != keys.rend(); ++key) inputs.push_back(Input::lift(*key));
    return inputs;
}

std::vector<Script::Command> commandsOf(const Words& words) {
    const std::string& name = words[0];
    const Words rest(words.begin() + 1, words.end());
    const auto count = [&](std::size_t least, std::size_t most, const char* form) {
        if (rest.size() < least || rest.size() > most) throw invalid_argument(std::string("expected: ") + form);
    };
    if (name == "unit") return {Script::AddUnit{readUnitWords(rest)}};
    if (name == "wall") return {Script::AddWall{readWallWords(rest)}};
    if (name == "mouse" || name == "key" || name == "focus") {
        std::vector<Script::Command> commands;
        for (const Input& input : inputsOf(words)) commands.push_back(Script::Give{input});
        return commands;
    }
    if (name == "select") {
        Script::Select select;
        for (const std::string& word : rest) select.units.push_back(unitNumber(word));
        return {select};
    }
    if (name == "go" || name == "then") {
        count(2, 2, name == "go" ? "go X Y" : "then X Y");
        return {Script::Go{{number(rest[0]), number(rest[1])}, name == "then"}};
    }
    if (name == "stop") return count(0, 0, "stop"), std::vector<Script::Command>{Script::Stop{}};
    if (name == "step") {
        count(1, 1, "step N");
        return {Script::Steps{whole(rest[0], 0, mostSteps, "the number of steps")}};
    }
    if (name == "rest") {
        count(0, 1, "rest [SECONDS]");
        const double seconds = rest.empty() ? usualRest : number(rest[0]);
        if (seconds < 0 || seconds > longestRest) throw invalid_argument("the time must be 0 to 1000000 seconds");
        return {Script::Rest{seconds}};
    }
    if (name == "print") return count(0, 0, "print"), std::vector<Script::Command>{Script::Print{}};
    if (name == "expect") {
        count(3, 4, "expect ID X Y [TOLERANCE]");
        const double tolerance = rest.size() == 4 ? number(rest[3]) : usualTolerance;
        if (tolerance < 0) throw invalid_argument("the tolerance must not be negative");
        return {Script::ExpectPlace{unitNumber(rest[0]), {number(rest[1]), number(rest[2])}, tolerance}};
    }
    if (name == "expect-state") {
        count(2, 2, "expect-state ID STATE");
        for (const State state : {State::Resting, State::Moving, State::Waiting, State::Held})
            if (rest[1] == nameOf(state)) return {Script::ExpectState{unitNumber(rest[0]), rest[1]}};
        throw invalid_argument("unknown state '" + rest[1] + "' (possible are resting, moving, waiting, held)");
    }
    if (name == "expect-no-overlap") return count(0, 0, "expect-no-overlap"), std::vector<Script::Command>{Script::ExpectNoOverlap{}};
    if (name == "picture") {
        count(1, 1, "picture FILE.ppm");
        if (!rest[0].ends_with(".ppm")) throw invalid_argument("the name of a picture ends with .ppm");
        return {Script::Picture{rest[0]}};
    }
    if (name == "quit") return count(0, 0, "quit"), std::vector<Script::Command>{Script::Quit{}};
    throw invalid_argument("unknown command '" + name + "'");
}

std::string twoDecimals(Point p) {
    char text[64];
    std::snprintf(text, sizeof text, "%.2f %.2f", p.x, p.y);
    std::replace(text, text + std::strlen(text), ',', '.');  // whatever the locale says
    return text;
}

}  // namespace

Script Script::read(std::istream& in, const std::string& name) {
    Script script;
    script.name_ = name;
    readLines(in, name, [&](int line, const Words& words) {
        try {
            for (Command& command : commandsOf(words)) script.lines_.push_back({line, std::move(command)});
        } catch (const invalid_argument& error) {
            throw errorAt(name, line, error.what());
        }
    });
    return script;
}

Script Script::readFile(const std::string& path) {
    struct stat info {};
    if (::stat(path.c_str(), &info) != 0) throw FileError(path + ": " + std::strerror(errno));
    if (S_ISDIR(info.st_mode)) throw FileError(path + ": is a folder");
    std::ifstream in(path, std::ios::binary);
    if (!in) throw FileError(path + ": " + std::strerror(errno));
    return read(in, path);
}

bool Script::wantsPictures() const {
    return std::any_of(lines_.begin(), lines_.end(), [](const Line& l) { return std::holds_alternative<Picture>(l.command); });
}

ScriptRun::ScriptRun(const Script& script, Commander& commander, Surroundings surroundings)
    : script_(script), commander_(commander), surroundings_(std::move(surroundings)) {}

void ScriptRun::fail(const std::string& what) {
    ++failures_;
    surroundings_.errors << script_.name() << ":" << script_.lines()[next_].number << ": " << what << "\n";
}

Unit ScriptRun::unitOf(UnitId id) const {
    if (const auto unit = commander_.world().unit(id)) return *unit;
    throw invalid_argument("there is no unit " + std::to_string(id));
}

void ScriptRun::simulate() {
    if (!commander_.paused()) commander_.world().step();
    commander_.pass(1.0 / World::stepsPerSecond);
    ++waited_;
}

bool ScriptRun::carryOut(const Script::Command& command, double now) {
    World& world = commander_.world();
    if (const auto* added = std::get_if<Script::AddUnit>(&command)) {
        Refusal why = Refusal::None;
        if (!world.addUnit(added->unit.centre, added->unit.spec, &why)) throw invalid_argument(std::string("the unit is not possible: ") + explain(why));
    } else if (const auto* wall = std::get_if<Script::AddWall>(&command)) {
        Refusal why = Refusal::None;
        if (!world.addWall(wall->area, &why)) throw invalid_argument(std::string("the wall is not possible: ") + explain(why));
    } else if (const auto* give = std::get_if<Script::Give>(&command)) {
        commander_.handle(give->input, now);
        if (const auto error = commander_.takeSaveError()) fail("the map is not saved: " + *error);
        if (commander_.wantsToEnd()) wantsToEnd_ = true;
    } else if (const auto* select = std::get_if<Script::Select>(&command)) {
        for (const UnitId id : select->units) unitOf(id);
        commander_.select(select->units);
    } else if (const auto* go = std::get_if<Script::Go>(&command)) {
        if (go->afterwards)
            world.goAfterwards(commander_.selection(), go->target);
        else
            world.go(commander_.selection(), go->target);
    } else if (std::get_if<Script::Stop>(&command)) {
        world.stop(commander_.selection());
    } else if (const auto* steps = std::get_if<Script::Steps>(&command)) {
        if (waited_ < steps->count) return simulate(), true;
    } else if (const auto* rest = std::get_if<Script::Rest>(&command)) {
        if (!world.atRest() && waited_ < rest->seconds * World::stepsPerSecond) return simulate(), true;
    } else if (std::get_if<Script::Print>(&command)) {
        for (const Unit& u : world.units())
            surroundings_.out << u.id << " " << twoDecimals(u.position) << " " << nameOf(u.state) << " " << (u.target ? twoDecimals(*u.target) : "-") << "\n";
        surroundings_.out.flush();
    } else if (const auto* place = std::get_if<Script::ExpectPlace>(&command)) {
        const Unit unit = unitOf(place->unit);
        if (distance(unit.position, place->place) > place->tolerance)
            fail("unit " + std::to_string(unit.id) + " was expected at " + twoDecimals(place->place) + ", it is at " + twoDecimals(unit.position));
    } else if (const auto* state = std::get_if<Script::ExpectState>(&command)) {
        const Unit unit = unitOf(state->unit);
        if (state->state != nameOf(unit.state))
            fail("unit " + std::to_string(unit.id) + " was expected to be " + state->state + ", it is " + nameOf(unit.state));
    } else if (std::get_if<Script::ExpectNoOverlap>(&command)) {
        if (const auto pair = world.findOverlap())
            fail("no overlap was expected, but the units " + std::to_string(pair->first) + " and " + std::to_string(pair->second) + " lie on top of each other");
    } else if (const auto* picture = std::get_if<Script::Picture>(&command)) {
        surroundings_.picture(picture->file, now);
    } else if (std::get_if<Script::Quit>(&command)) {
        wantsToEnd_ = true;
    }
    return false;
}

bool ScriptRun::step(double now) {
    while (next_ < script_.lines().size() && !wantsToEnd_) {
        const Script::Line& line = script_.lines()[next_];
        try {
            if (carryOut(line.command, now)) return true;
        } catch (const invalid_argument& error) {
            throw errorAt(script_.name(), line.number, error.what());
        }
        waited_ = 0;
        ++next_;
    }
    return false;
}

int runScript(const Script& script, Commander& commander, const ScriptRun::Surroundings& surroundings, const std::function<bool()>& goesOn) {
    ScriptRun run(script, commander, surroundings);
    for (long steps = 0; goesOn() && run.step(static_cast<double>(steps) / World::stepsPerSecond); ++steps) {
    }
    return run.failures() == 0 ? 0 : 1;
}

}  // namespace muster
