// Reading and writing of level texts.
#include <algorithm>
#include <functional>
#include <set>

#include "core/level.hpp"
#include "core/lines.hpp"

namespace marble {
namespace {

constexpr std::size_t largestLevelFile = 64 * 1024;
constexpr std::array<const char*, 4> groundNames{"stone", "sand", "grass", "snow"};  // in the order of Ground

// One key of a level text. Keys that change what happens in a run belong to the check sum.
struct Field {
    const char* key;
    int count;       // numbers in the value, 0 for a word or a text
    real low;
    real high;
    bool needed;
    bool playing;
    std::function<void(Level&, const std::vector<double>&, const std::string&, int)> read;
    std::function<std::string(const Level&)> write;  // empty text: not written
};

std::string join(const vec3& v) { return writeReal(v.x) + " " + writeReal(v.y) + " " + writeReal(v.z); }

template <typename Pick>
Field number(const char* key, Pick pick, real low, real high, bool needed, bool playing) {
    return {key, 1, low, high, needed, playing,
            [pick](Level& l, const std::vector<double>& v, const std::string&, int) { pick(l) = v[0]; },
            [pick](const Level& l) { return writeReal(pick(const_cast<Level&>(l))); }};
}

template <typename Pick>
Field triple(const char* key, Pick pick, real low, real high, bool needed, bool playing) {
    return {key, 3, low, high, needed, playing,
            [pick](Level& l, const std::vector<double>& v, const std::string&, int) { pick(l) = vec3(v[0], v[1], v[2]); },
            [pick](const Level& l) { return join(pick(const_cast<Level&>(l))); }};
}

template <typename Pick>
Field words(const char* key, std::size_t longest, Pick pick, bool needed) {
    return {key, 0, 0, 0, needed, false,
            [pick, longest](Level& l, const std::vector<double>&, const std::string& text, int line) {
                if (text.empty() || text.size() > longest) {
                    throw TextError(line, "expected a text of 1 to " + std::to_string(longest) + " characters");
                }
                for (const char c : text) {
                    if (c < 32 || c > 126) throw TextError(line, "only printable ASCII characters can be shown");
                }
                pick(l) = text;
            },
            [pick](const Level& l) { return pick(const_cast<Level&>(l)); }};
}

// Not written for landscapes that stand still.
Field onlyMoving(Field field) {
    field.write = [write = field.write](const Level& l) { return l.shape.moves() ? write(l) : std::string(); };
    return field;
}

// The value of `cut` and `core`: a word and one or two numbers.
void readTrim(const std::string& text, int line, const char* flat, Trim& kind, real& size, real* wide) {
    const std::size_t gap = std::min(text.find_first_of(" \t"), text.size());
    const std::string word = text.substr(0, gap);
    const std::vector<double> numbers = readReals(std::string_view(text).substr(gap), line);
    const bool isBall = word == "ball" && numbers.size() == 1 && numbers[0] > 0;
    const bool isFlat = word == flat && numbers.size() == (wide != nullptr ? 2u : 1u) && (wide == nullptr || numbers[1] > 0);
    if ((!isBall && !isFlat) || abs(numbers.front()) > 1000 || abs(numbers.back()) > 1000) {
        throw TextError(line, std::string("expected 'ball RADIUS' or '") + flat + " HEIGHT" +
                                  (wide != nullptr ? " RADIUS" : "") + "' with numbers up to 1000");
    }
    kind = isBall ? Trim::ball : Trim::plane;
    size = numbers[0];
    if (wide != nullptr) *wide = isBall ? 0 : numbers[1];
}

const std::vector<Field>& fields() {
    static const std::vector<Field> all = {
        words("name", 40, [](Level& l) -> std::string& { return l.name; }, true),
        words("kind", 12, [](Level& l) -> std::string& { return l.kind; }, false),
        {"symmetry", 0, 0, 0, false, true,
         [](Level& l, const std::vector<double>&, const std::string& text, int line) {
             if (l.shape.mirrorCount > 0) throw TextError(line, "'symmetry' must come before every 'mirror'");
             if (!setSymmetry(l.shape, text)) {
                 throw TextError(line, "unknown symmetry '" + text +
                                           "' (cube, sponge, pyramid, crystal, wheel3 to wheel9)");
             }
         },
         [](const Level&) { return std::string(); }},
        {"mirror", 4, -1000, 1000, false, true,
         [](Level& l, const std::vector<double>& v, const std::string&, int line) {
             if (l.shape.mirrorCount >= mostMirrors) {
                 throw TextError(line, "more than " + std::to_string(mostMirrors) + " mirrors");
             }
             const vec3 normal(v[0], v[1], v[2]);
             const real size = length(normal);
             if (!(size > 1e-6)) throw TextError(line, "a mirror needs a direction");
             // A direction that is as good as normal stays as it is, so that writing and reading change nothing.
             l.shape.mirrors[static_cast<std::size_t>(l.shape.mirrorCount++)] = {
                 abs(size - 1.0) < 1e-12 ? normal : normal / size, v[3]};
         },
         [](const Level& l) {
             std::string all_;
             for (int m = 0; m < l.shape.mirrorCount; ++m) {
                 const Mirror& mirror = l.shape.mirrors[static_cast<std::size_t>(m)];
                 all_ += (m > 0 ? "\nmirror = " : "") + join(mirror.normal) + " " + writeReal(mirror.distance);
             }
             return all_;
         }},
        {"rounds", 1, 0, mostRounds, true, true,
         [](Level& l, const std::vector<double>& v, const std::string&, int line) {
             if (v[0] != std::floor(v[0])) throw TextError(line, "expected a whole number");
             l.shape.rounds = static_cast<int>(v[0]);
         },
         [](const Level& l) { return std::to_string(l.shape.rounds); }},
        number("scale", [](Level& l) -> real& { return l.shape.scale; }, 1.05, 8, true, true),
        triple("turn", [](Level& l) -> vec3& { return l.shape.turn; }, -360, 360, false, true),
        triple("shift", [](Level& l) -> vec3& { return l.shape.shift; }, -100, 100, true, true),
        triple("leaf", [](Level& l) -> vec3& { return l.shape.leafHalf; }, 0, 100, false, true),
        number("rounding", [](Level& l) -> real& { return l.shape.leafRound; }, 0, 100, false, true),
        {"cut", 0, 0, 0, false, true,
         [](Level& l, const std::vector<double>&, const std::string& text, int line) {
             readTrim(text, line, "plane", l.shape.cut, l.shape.cutSize, nullptr);
         },
         [](const Level& l) {
             if (l.shape.cut == Trim::nothing) return std::string();
             return (l.shape.cut == Trim::ball ? "ball " : "plane ") + writeReal(l.shape.cutSize);
         }},
        {"core", 0, 0, 0, false, true,
         [](Level& l, const std::vector<double>&, const std::string& text, int line) {
             readTrim(text, line, "table", l.shape.core, l.shape.coreSize, &l.shape.coreWide);
         },
         [](const Level& l) {
             if (l.shape.core == Trim::nothing) return std::string();
             if (l.shape.core == Trim::ball) return "ball " + writeReal(l.shape.coreSize);
             return "table " + writeReal(l.shape.coreSize) + " " + writeReal(l.shape.coreWide);
         }},
        onlyMoving(triple("swing_turn", [](Level& l) -> vec3& { return l.shape.swingTurn; }, -360, 360, false, true)),
        onlyMoving(triple("swing_shift", [](Level& l) -> vec3& { return l.shape.swingShift; }, -100, 100, false, true)),
        onlyMoving(number("swing_period", [](Level& l) -> real& { return l.shape.swingPeriod; }, 0, 3600, false, true)),
        {"gravity", 0, 0, 0, false, true,
         [](Level& l, const std::vector<double>&, const std::string& text, int line) {
             if (text != "down" && text != "centre") throw TextError(line, "expected 'down' or 'centre'");
             l.planet = text == "centre";
         },
         [](const Level& l) { return std::string(l.planet ? "centre" : "down"); }},
        number("radius", [](Level& l) -> real& { return l.radius; }, 0.001, 10, true, true),
        triple("start", [](Level& l) -> vec3& { return l.start; }, -1000, 1000, true, true),
        number("heading", [](Level& l) -> real& { return l.heading; }, -360, 360, false, false),
        triple("flag", [](Level& l) -> vec3& { return l.flag; }, -1000, 1000, true, true),
        number("limit", [](Level& l) -> real& { return l.limit; }, -1000, 1000, true, true),
        {"medals", 3, 1, 359999, false, false,
         [](Level& l, const std::vector<double>& v, const std::string&, int line) {
             for (std::size_t i = 0; i < 3; ++i) {
                 if (v[i] != std::floor(v[i])) throw TextError(line, "expected whole numbers of steps");
                 if (i > 0 && v[i] < v[i - 1]) throw TextError(line, "medal times must grow from gold to bronze");
                 l.medals[i] = static_cast<int>(v[i]);
             }
         },
         [](const Level& l) {
             if (l.medals[0] == 0) return std::string();
             return std::to_string(l.medals[0]) + " " + std::to_string(l.medals[1]) + " " + std::to_string(l.medals[2]);
         }},
        number("sun_height", [](Level& l) -> real& { return l.look.sunHeight; }, 1, 90, false, false),
        number("sun_heading", [](Level& l) -> real& { return l.look.sunHeading; }, -360, 360, false, false),
        triple("sun", [](Level& l) -> vec3& { return l.look.sun; }, 0, 4, false, false),
        triple("zenith", [](Level& l) -> vec3& { return l.look.zenith; }, 0, 4, false, false),
        triple("horizon", [](Level& l) -> vec3& { return l.look.horizon; }, 0, 4, false, false),
        triple("stone_a", [](Level& l) -> vec3& { return l.look.stoneA; }, 0, 4, false, false),
        triple("stone_b", [](Level& l) -> vec3& { return l.look.stoneB; }, 0, 4, false, false),
        triple("stone_c", [](Level& l) -> vec3& { return l.look.stoneC; }, 0, 4, false, false),
        number("layers", [](Level& l) -> real& { return l.look.layers; }, 0, 1, false, false),
        number("cracks", [](Level& l) -> real& { return l.look.cracks; }, 0, 1, false, false),
        number("polish", [](Level& l) -> real& { return l.look.polish; }, 0, 1, false, false),
        {"ground", 0, 0, 0, false, false,
         [](Level& l, const std::vector<double>&, const std::string& text, int line) {
             const auto found = std::find(groundNames.begin(), groundNames.end(), text);
             if (found == groundNames.end()) throw TextError(line, "expected 'stone', 'sand', 'grass' or 'snow'");
             l.look.ground = static_cast<Ground>(found - groundNames.begin());
         },
         [](const Level& l) { return std::string(groundNames[static_cast<std::size_t>(l.look.ground)]); }},
        triple("ground_colour", [](Level& l) -> vec3& { return l.look.groundColour; }, 0, 4, false, false),
        number("clouds", [](Level& l) -> real& { return l.look.clouds; }, 0, 1, false, false),
        triple("glass", [](Level& l) -> vec3& { return l.look.glass; }, 0, 4, false, false),
        triple("flag_colour", [](Level& l) -> vec3& { return l.look.flag; }, 0, 4, false, false),
    };
    return all;
}

std::string writeFields(const Level& level, bool onlyPlaying) {
    std::string text;
    for (const Field& field : fields()) {
        if (onlyPlaying && !field.playing) {
            continue;
        }
        const std::string value = field.write(level);
        if (!value.empty()) {
            text += std::string(field.key) + " = " + value + "\n";
        }
    }
    return text;
}

}  // namespace

std::string writeLevel(const Level& level) { return writeFields(level, false); }

Level readLevel(std::string_view text) {
    Level level;
    level.kind = "own";
    std::set<std::string> seen;
    int number = 0;
    for (const std::string_view raw : textLines(text)) {
        const std::optional<KeyLine> line = readKeyLine(raw, ++number);
        if (!line) {
            continue;
        }
        const Field* field = nullptr;
        for (const Field& candidate : fields()) {
            if (line->key == candidate.key) field = &candidate;
        }
        if (field == nullptr) {
            throw TextError(number, "unknown key '" + line->key + "'");
        }
        if (!seen.insert(line->key).second && line->key != "mirror") {
            throw TextError(number, "'" + line->key + "' appears twice");
        }
        if (line->value.empty()) {
            throw TextError(number, "'" + line->key + "' has no value");
        }
        std::vector<double> values;
        if (field->count > 0) {
            values = readReals(line->value, number);
            if (values.size() != static_cast<std::size_t>(field->count)) {
                throw TextError(number, "'" + line->key + "' needs " + std::to_string(field->count) +
                                            (field->count == 1 ? " number" : " numbers"));
            }
            for (const double value : values) {
                if (value < field->low || value > field->high) {
                    throw TextError(number, "'" + line->key + "' must be between " + writeReal(field->low) + " and " +
                                                writeReal(field->high));
                }
            }
        }
        field->read(level, values, line->value, number);
    }
    for (const Field& field : fields()) {
        if (field.needed && seen.count(field.key) == 0) {
            throw TextError(number, std::string("the text ends, but '") + field.key + "' is missing");
        }
    }
    if (level.planet && !(length(level.start) > 0 && length(level.flag) > 0)) {
        throw TextError(number, "on a planet neither start nor flag can be at the centre");
    }
    if (level.lost(level.start)) {
        throw TextError(number, "the start is beyond 'limit'");
    }
    level.sum = checkSum(writeFields(level, true));
    return level;
}

Level readLevelFile(const std::string& path) {
    return readLevel(readWholeFile(path, largestLevelFile));
}

}  // namespace marble
