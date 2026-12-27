#include "simulation.h"

#include "clock.h"
#include "options.h"

#include <algorithm>
#include <cmath>
#include <locale>
#include <ostream>
#include <sstream>

namespace pong {
namespace {

// Digits with at most one point, as "2", "0.25" or ".5". The language settings of the computer have no influence.
std::optional<double> parseNumber(const std::string& text, double high) {
    if (text.find_first_not_of("0123456789.") != std::string::npos ||
        text.find_first_of("0123456789") == std::string::npos || text.find('.') != text.rfind('.')) {
        return std::nullopt;
    }
    std::istringstream stream(text);
    stream.imbue(std::locale::classic());
    double value = 0;
    if (!(stream >> value) || !(value <= high)) {
        return std::nullopt;
    }
    return value;
}

std::string limitText(double limit) {
    std::ostringstream text;
    text.imbue(std::locale::classic());
    text << limit;
    return text.str();
}

const char* nameOf(Game::Screen screen) {
    switch (screen) {
    case Game::Screen::Title:
        return "title";
    case Game::Screen::Waiting:
        return "waiting";
    case Game::Screen::Rally:
        return "rally";
    case Game::Screen::Paused:
        return "paused";
    case Game::Screen::Over:
        break;
    }
    return "over";
}

} // namespace

Script parseScript(const std::string& text) {
    Script script;
    std::istringstream lines(text);
    std::string line;
    for (long number = 1; std::getline(lines, line); ++number) {
        const auto fault = [&](const std::string& message) {
            script.faults.push_back(std::to_string(number) + ": " + message);
        };
        line.resize(std::min(line.find('#'), line.size()));
        std::vector<std::string> words;
        for (std::size_t end = 0;;) {
            const std::size_t begin = line.find_first_not_of(" \t\r", end);
            if (begin == std::string::npos) {
                break;
            }
            end = std::min(line.find_first_of(" \t\r", begin), line.size());
            words.push_back(line.substr(begin, end - begin));
        }
        if (words.empty()) {
            continue;
        }

        const std::string& name = words[0];
        Command command;
        double limit = -1; // no number
        if (name == "run") {
            command.kind = Command::Kind::Run;
            limit = kLongestRun;
        } else if (name == "right" || name == "left") {
            command.kind = name == "right" ? Command::Kind::Right : Command::Kind::Left;
            limit = kFieldHeight;
        } else if (name == "serve") {
            command.kind = Command::Kind::Serve;
        } else if (name == "pause") {
            command.kind = Command::Kind::Pause;
        } else if (name == "state") {
            command.kind = Command::Kind::State;
        } else {
            fault("unknown command \"" + printable(name) + "\"");
            continue;
        }

        if (limit < 0) {
            if (words.size() > 1) {
                fault("\"" + name + "\" stands alone");
                continue;
            }
        } else {
            const auto value = words.size() == 2 ? parseNumber(words[1], limit) : std::nullopt;
            if (!value) {
                fault("\"" + name + "\" needs one number from 0 to " + limitText(limit));
                continue;
            }
            command.value = *value;
        }
        script.commands.push_back(command);
    }
    return script;
}

std::string describe(const Game& game) {
    std::ostringstream text;
    text.imbue(std::locale::classic());
    text.setf(std::ios::fixed);
    text.precision(3);
    const auto number = [](double value) { return std::abs(value) < 0.0005 ? 0.0 : value; }; // never "-0.000"
    const Match& match = game.match();
    const Ball& ball = match.ball();
    text << "time " << static_cast<double>(game.steps()) / kStepsPerSecond;
    text << " ball " << number(ball.x) << ' ' << number(ball.y);
    text << " speed " << number(ball.vx) << ' ' << number(ball.vy);
    text << " left " << match.paddle(Side::Left) << " right " << match.paddle(Side::Right);
    text << " score " << match.score(Side::Left) << ' ' << match.score(Side::Right);
    text << ' ' << nameOf(game.screen());
    return text.str();
}

void runScript(const std::vector<Command>& commands, const GameSettings& settings, std::ostream& out) {
    Game game(settings);
    game.pressButton(); // there is nobody to read the title
    StepClock clock;
    for (const Command& command : commands) {
        switch (command.kind) {
        case Command::Kind::Run:
            // While the game stands still the clock stands still as well. Otherwise a pause would use up the part of
            // a step that is due, and the ball would be one step ahead afterwards.
            if (game.isMoving()) {
                for (long steps = clock.stepsFor(command.value); steps > 0; --steps) {
                    game.step();
                }
            }
            break;
        case Command::Kind::Serve:
            game.pressButton();
            break;
        case Command::Kind::Right:
            game.place(Side::Right, command.value);
            break;
        case Command::Kind::Left:
            game.place(Side::Left, command.value);
            break;
        case Command::Kind::Pause:
            game.press(Key::Pause);
            game.release(Key::Pause);
            break;
        case Command::Kind::State:
            out << describe(game) << '\n';
            if (!out) {
                return;
            }
            break;
        }
    }
}

int simulate(const std::string& text, const std::string& name, const GameSettings& settings, std::ostream& out,
             std::ostream& errors) {
    if (text.size() > kLongestScript) {
        errors << "pong: " << name << " is larger than 1 MB\n";
        return 1;
    }

    const Script script = parseScript(text);
    if (!script.faults.empty()) {
        constexpr std::size_t kMostFaults = 20;
        for (std::size_t i = 0; i < script.faults.size() && i < kMostFaults; ++i) {
            errors << name << ':' << script.faults[i] << '\n';
        }
        if (script.faults.size() > kMostFaults) {
            errors << name << ": " << script.faults.size() - kMostFaults << " more faulty lines\n";
        }
        return 3;
    }

    runScript(script.commands, settings, out);
    out.flush();
    if (!out) {
        errors << "pong: the output cannot be written\n";
        return 1;
    }
    return 0;
}

} // namespace pong
