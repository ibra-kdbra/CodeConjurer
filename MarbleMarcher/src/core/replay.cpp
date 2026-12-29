#include "core/replay.hpp"

#include <algorithm>
#include <cstdio>

#include "core/lines.hpp"
#include "core/version.hpp"

namespace marble {
namespace {

constexpr std::size_t largestReplay = 16 * 1024 * 1024;
constexpr std::string_view firstLine = "marblemarcher replay ";
constexpr std::string_view keyLetters = "wsad";  // in the order of the bits in Steering

std::string keysText(std::uint8_t keys) {
    std::string text;
    for (std::size_t bit = 0; bit < keyLetters.size(); ++bit) {
        if (keys >> bit & 1) text += keyLetters[bit];
    }
    return text.empty() ? "-" : text;
}

std::optional<std::uint8_t> readKeys(std::string_view text) {
    if (text == "-") {
        return std::uint8_t{0};
    }
    std::uint8_t keys = 0;
    for (const char c : text) {
        const std::size_t bit = keyLetters.find(c);
        if (bit == std::string_view::npos || (keys >> bit & 1)) return std::nullopt;
        keys = static_cast<std::uint8_t>(keys | (1u << bit));
    }
    return text.empty() ? std::nullopt : std::optional(keys);
}

std::string_view nextWord(std::string_view& text) {
    text = trimmedText(text);
    const std::size_t end = std::min(text.find_first_of(" \t"), text.size());
    const std::string_view word = text.substr(0, end);
    text.remove_prefix(end);
    return word;
}

}  // namespace

void Replay::add(const Steering& steering, std::int64_t steps) {
    if (steps <= 0) {
        return;
    }
    total_ += steps;
    if (!stretches_.empty() && stretches_.back().steering == steering) {
        stretches_.back().steps += steps;
    } else {
        stretches_.push_back({steps, steering});
    }
}

std::string Replay::text() const {
    std::string text = std::string(firstLine) + std::to_string(replayFormat) + "\n";
    text += "program = " + program + "\n";
    text += "level = " + std::to_string(levelNumber) + "\n";
    text += "name = " + levelName + "\n";
    text += "sum = " + levelSum + "\n";
    text += "result = " + (result ? std::to_string(*result) : std::string("not finished")) + "\n";
    text += "inputs\n";
    for (const Stretch& stretch : stretches_) {
        text += std::to_string(stretch.steps) + " " + keysText(stretch.steering.keys) + " " +
                std::to_string(stretch.steering.heading) + "\n";
    }
    text += "end\n";
    return text;
}

Replay Replay::read(std::string_view text) {
    const std::vector<std::string_view> lines = textLines(text);
    if (lines.empty() || lines[0].substr(0, firstLine.size()) != firstLine) {
        throw TextError(1, "this is not a replay");
    }
    const auto format = readWhole(trimmedText(lines[0].substr(firstLine.size())));
    if (!format) {
        throw TextError(1, "this is not a replay");
    }
    if (*format != replayFormat) {
        throw TextError(1, "replay format " + std::to_string(*format) + ", but this program reads format " +
                               std::to_string(replayFormat));
    }

    Replay replay;
    bool haveLevel = false;
    bool haveResult = false;
    std::size_t i = 1;
    for (;; ++i) {
        const int number = static_cast<int>(i) + 1;
        if (i >= lines.size()) {
            throw TextError(number, "the file ends before 'inputs'");
        }
        if (trimmedText(lines[i]) == "inputs") {
            ++i;
            break;
        }
        const std::optional<KeyLine> line = readKeyLine(lines[i], number);
        if (!line) {
            continue;
        }
        if (line->key == "program") {
            replay.program = line->value;
        } else if (line->key == "name") {
            replay.levelName = line->value;
        } else if (line->key == "sum") {
            replay.levelSum = line->value;
        } else if (line->key == "level") {
            const auto level = readWhole(line->value);
            if (!level || *level < 0 || *level > 200) throw TextError(number, "expected a level number from 0 to 200");
            replay.levelNumber = static_cast<int>(*level);
            haveLevel = true;
        } else if (line->key == "result") {
            haveResult = true;
            if (line->value != "not finished") {
                replay.result = readWhole(line->value);
                if (!replay.result || *replay.result < 1 || *replay.result > longestRun) {
                    throw TextError(number, "expected a number of steps or 'not finished'");
                }
            }
        } else {
            throw TextError(number, "unknown key '" + line->key + "'");
        }
    }
    if (!haveLevel || !haveResult || replay.levelSum.empty()) {
        throw TextError(static_cast<int>(i), "'level', 'sum' or 'result' is missing before 'inputs'");
    }

    for (;; ++i) {
        const int number = static_cast<int>(i) + 1;
        if (i >= lines.size()) {
            throw TextError(number, "the file ends without 'end'");
        }
        std::string_view rest = trimmedText(lines[i]);
        if (rest == "end") {
            break;
        }
        const auto steps = readWhole(nextWord(rest));
        const auto keys = readKeys(nextWord(rest));
        const auto heading = readWhole(nextWord(rest));
        if (!steps || !keys || !heading || !trimmedText(rest).empty()) {
            throw TextError(number, "expected 'STEPS KEYS HEADING', for example '30 wd 1024'");
        }
        if (*steps < 1 || *steps > longestRun || replay.total_ + *steps > longestRun) {
            throw TextError(number, "the run is longer than 100 minutes or has a stretch without steps");
        }
        if (*heading < 0 || *heading > 65535) {
            throw TextError(number, "the heading must be between 0 and 65535");
        }
        replay.add({*keys, static_cast<std::uint16_t>(*heading)}, *steps);
    }
    return replay;
}

Replay Replay::readFile(const std::string& path) { return read(readWholeFile(path, largestReplay)); }

std::optional<Steering> Replay::Reader::next() {
    if (stretch_ >= replay_->stretches_.size()) {
        return std::nullopt;
    }
    const Stretch& stretch = replay_->stretches_[stretch_];
    if (++used_ >= stretch.steps) {
        ++stretch_;
        used_ = 0;
    }
    return stretch.steering;
}

Run playReplay(const Replay& replay, const Level& level) {
    Run run(level);
    Replay::Reader reader(replay);
    while (run.state() == Run::State::rolling) {
        const std::optional<Steering> steering = reader.next();
        if (!steering) {
            break;
        }
        run.step(*steering);
    }
    return run;
}

std::string timeText(std::int64_t steps) {
    const std::int64_t shown = std::clamp<std::int64_t>((steps * 1000 + stepsPerSecond / 2) / stepsPerSecond, 0,
                                                        100 * 60000 - 1);
    char buffer[32];
    std::snprintf(buffer, sizeof buffer, "%d:%02d.%03d", static_cast<int>(shown / 60000),
                  static_cast<int>(shown / 1000 % 60), static_cast<int>(shown % 1000));
    return buffer;
}

std::string clockText(std::int64_t steps) {
    const std::int64_t shown = std::clamp<std::int64_t>(steps, 0, longestRun - 1);
    char buffer[32];
    std::snprintf(buffer, sizeof buffer, "%02d:%02d:%02d", static_cast<int>(shown / 3600),
                  static_cast<int>(shown / 60 % 60), static_cast<int>(shown % 60));
    return buffer;
}

}  // namespace marble
