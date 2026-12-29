#include "muster/map.hpp"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>

namespace muster {
namespace {

double numberIn(const std::string& word, const char* what) {
    const auto value = readNumber(word);
    if (!value) throw std::invalid_argument(std::string(what) + " is not a number: '" + word + "'");
    return *value;
}

std::string hexColour(std::uint32_t colour) {
    std::string text(6, '0');
    for (std::size_t i = 6; i-- > 0; colour >>= 4) text[i] = "0123456789abcdef"[colour & 15];
    return text;
}

std::uint32_t colourIn(const std::string& word) {
    std::uint32_t colour = 0;
    if (word.size() != 6) throw std::invalid_argument("a colour has six hexadecimal digits, not '" + word + "'");
    for (const char c : word) {
        const char* digits = "0123456789abcdef";
        const char* at = std::strchr(digits, c >= 'A' && c <= 'F' ? c - 'A' + 'a' : c);
        if (!at || c == '\0') throw std::invalid_argument("a colour has six hexadecimal digits, not '" + word + "'");
        colour = colour * 16 + static_cast<std::uint32_t>(at - digits);
    }
    return colour;
}

// Writes everything or says why not.
std::optional<std::string> writeAll(int file, const std::string& text) {
    std::size_t done = 0;
    while (done < text.size()) {
        const ssize_t now = ::write(file, text.data() + done, text.size() - done);
        if (now < 0 && errno == EINTR) continue;
        if (now <= 0) return std::strerror(now < 0 ? errno : EIO);
        done += static_cast<std::size_t>(now);
    }
    if (::fsync(file) != 0 && errno != EINVAL && errno != EROFS) return std::strerror(errno);
    return std::nullopt;
}

}  // namespace

UnitLine readUnitWords(const std::vector<std::string>& words) {
    if (words.size() < 2) throw std::invalid_argument("a unit needs x and y");
    UnitLine unit;
    unit.centre = {numberIn(words[0], "x"), numberIn(words[1], "y")};
    std::vector<std::string> seen;
    for (std::size_t i = 2; i < words.size(); i += 2) {
        const std::string& name = words[i];
        if (name != "size" && name != "speed" && name != "colour" && name != "kind")
            throw std::invalid_argument("unknown or surplus word '" + name + "' (possible are size, speed, colour, kind)");
        if (i + 1 == words.size()) throw std::invalid_argument("there is no value after '" + name + "'");
        if (std::find(seen.begin(), seen.end(), name) != seen.end()) throw std::invalid_argument("'" + name + "' appears twice");
        seen.push_back(name);
        const std::string& value = words[i + 1];
        if (name == "size") {
            unit.spec.size = numberIn(value, "the size");
            if (unit.spec.size < World::smallestUnit || unit.spec.size > World::largestUnit) throw std::invalid_argument("the size must be 8 to 200");
        } else if (name == "speed") {
            unit.spec.speed = numberIn(value, "the speed");
            if (unit.spec.speed < World::slowest || unit.spec.speed > World::fastest) throw std::invalid_argument("the speed must be 1 to 5000");
        } else if (name == "colour") {
            unit.spec.colour = colourIn(value);
        } else {
            const auto kind = readInteger(value, 0, 1'000'000);
            if (!kind) throw std::invalid_argument("the kind must be a whole number from 0 to 1000000");
            unit.spec.kind = *kind;
        }
    }
    return unit;
}

Rect readWallWords(const std::vector<std::string>& words) {
    if (words.size() != 4) throw std::invalid_argument("a wall needs x, y, width and height");
    const double x = numberIn(words[0], "x");
    const double y = numberIn(words[1], "y");
    const double width = numberIn(words[2], "the width");
    const double height = numberIn(words[3], "the height");
    if (width < 1 || height < 1) throw std::invalid_argument("width and height must be at least 1");
    return {x, y, x + width, y + height};
}

World readMap(std::istream& in, const std::string& name, WorldSize usual) {
    std::optional<World> world;
    readLines(in, name, [&](int line, const std::vector<std::string>& words) {
        try {
            const std::vector<std::string> rest(words.begin() + 1, words.end());
            if (words[0] == "world") {
                if (world) throw std::invalid_argument("'world' must be the first line and there is only one");
                if (rest.size() != 2) throw std::invalid_argument("a world needs width and height");
                world.emplace(numberIn(rest[0], "the width"), numberIn(rest[1], "the height"));
                return;
            }
            if (words[0] != "unit" && words[0] != "wall")
                throw std::invalid_argument("unknown word '" + words[0] + "' (possible are world, wall, unit)");
            if (!world) world.emplace(usual.width, usual.height);
            Refusal why = Refusal::None;
            if (words[0] == "unit") {
                const UnitLine unit = readUnitWords(rest);
                if (!world->addUnit(unit.centre, unit.spec, &why)) throw std::invalid_argument(std::string("the unit is not possible: ") + explain(why));
            } else if (!world->addWall(readWallWords(rest), &why)) {
                throw std::invalid_argument(std::string("the wall is not possible: ") + explain(why));
            }
        } catch (const std::invalid_argument& error) {
            throw errorAt(name, line, error.what());
        }
    });
    if (!world) world.emplace(usual.width, usual.height);
    return std::move(*world);
}

World readMapFile(const std::string& path, WorldSize usual) {
    struct stat info {};
    if (::stat(path.c_str(), &info) != 0) throw FileError(path + ": " + std::strerror(errno));
    if (S_ISDIR(info.st_mode)) throw FileError(path + ": is a folder");
    std::ifstream in(path, std::ios::binary);
    if (!in) throw FileError(path + ": " + std::strerror(errno));
    return readMap(in, path, usual);
}

std::string writeMap(const World& world) {
    std::string text = "world " + writeCoordinate(world.width()) + " " + writeCoordinate(world.height()) + "\n";
    for (const Wall& wall : world.walls()) {
        const Rect& a = wall.area;
        const std::string x = writeCoordinate(a.left);
        const std::string y = writeCoordinate(a.top);
        // The corner is read as it is written, so the size must fit to that.
        const double left = *readNumber(x);
        const double top = *readNumber(y);
        text += "wall " + x + " " + y + " " + writeCoordinate(a.right - left, left) + " " + writeCoordinate(a.bottom - top, top) + "\n";
    }
    const std::vector<Unit> units = world.units();
    std::vector<Point> places;
    bool inHand = false;
    for (const Unit& unit : units) {
        places.push_back(world.finalPlace(unit.id));
        inHand = inHand || unit.state == State::Held;
    }
    if (inHand) {
        // A unit in the hand has no place of its own: it gets the nearest one that the others leave free.
        World others(world.width(), world.height());
        for (const Wall& wall : world.walls()) others.addWall(wall.area);
        for (std::size_t i = 0; i < units.size(); ++i)
            if (units[i].state != State::Held) others.addUnit(places[i], units[i].spec);
        for (std::size_t i = 0; i < units.size(); ++i) {
            if (units[i].state != State::Held) continue;
            if (const auto id = others.addUnitNear(units[i].position, units[i].spec)) places[i] = others.unit(*id)->position;
        }
    }
    const UnitSpec usual;
    for (std::size_t i = 0; i < units.size(); ++i) {
        const Unit& unit = units[i];
        const Point place = places[i];
        text += "unit " + writeCoordinate(place.x) + " " + writeCoordinate(place.y);
        if (unit.spec.size != usual.size) text += " size " + writeCoordinate(unit.spec.size);
        if (unit.spec.speed != usual.speed) text += " speed " + writeCoordinate(unit.spec.speed);
        if (unit.spec.colour != usual.colour) text += " colour " + hexColour(unit.spec.colour);
        if (unit.spec.kind != usual.kind) text += " kind " + std::to_string(unit.spec.kind);
        text += "\n";
    }
    return text;
}

std::optional<std::string> saveMap(const World& world, const std::string& path) { return saveFile(path, writeMap(world)); }

std::optional<std::string> saveFile(const std::string& wantedPath, const std::string& contents) {
    std::string path = wantedPath;
    std::error_code noFile;
    // A link stays a link; the file behind it is written.
    if (const auto real = std::filesystem::canonical(path, noFile); !noFile) path = real.string();
    struct stat info {};
    const bool exists = ::stat(path.c_str(), &info) == 0;
    if (exists && !S_ISREG(info.st_mode)) return path + ": is not a normal file";
    std::string fresh;
    int file = -1;
    for (int i = 0; i < 100 && file < 0; ++i) {
        fresh = path + ".new" + std::to_string(::getpid()) + "-" + std::to_string(i);
        file = ::open(fresh.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0666);
        if (file < 0 && errno != EEXIST) break;
    }
    if (file < 0) return path + ": " + std::strerror(errno);
    std::optional<std::string> error = writeAll(file, contents);
    if (!error && exists && ::fchmod(file, info.st_mode & 07777) != 0) error = std::strerror(errno);
    if (::close(file) != 0 && !error) error = std::strerror(errno);
    if (!error && std::rename(fresh.c_str(), path.c_str()) != 0) error = std::strerror(errno);
    if (!error) return std::nullopt;
    ::unlink(fresh.c_str());
    return path + ": " + *error;
}

}  // namespace muster
