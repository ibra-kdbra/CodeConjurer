#include "core/commands.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iomanip>
#include <thread>

#include "core/audit.hpp"
#include "core/course.hpp"
#include "core/lines.hpp"
#include "core/tracer.hpp"

namespace marble {

std::atomic<bool> stopRequested{false};

Level chosenLevel(const Options& options, const Replay* replay) {
    const std::vector<Level>& levels = allLevels();
    Level level;
    if (!options.levelFile.empty()) {
        level = readLevelFile(options.levelFile);
    } else {
        const int number = options.level ? *options.level : replay != nullptr ? replay->levelNumber : 1;
        if (number == 0) {
            throw UsageError("the replay belongs to a level from a file ('" + replay->levelName + "'); name it with --level-file");
        }
        if (number < 1 || number > static_cast<int>(levels.size())) {
            throw UsageError("there is no level " + std::to_string(number) + ", only 1 to " + std::to_string(levels.size()));
        }
        level = levels[static_cast<std::size_t>(number - 1)];
    }
    if (replay != nullptr && replay->levelSum != level.sum) {
        throw UsageError("the replay was made for another version of the level '" + replay->levelName + "' (check sum " + replay->levelSum +
                         ", this one is '" + level.name + "' with " + level.sum + ")");
    }
    return level;
}

int listLevels(const Store& store, Streams streams) {
    streams.out << " no  name                  kind      best time\n";
    int number = 0;
    for (const Level& level : allLevels()) {
        ++number;
        const auto best = store.best(number, level);
        streams.out << std::right << std::setw(3) << number << "  " << std::left << std::setw(20) << level.name << "  " << std::setw(8)
                    << level.kind << "  " << (best ? timeText(*best) : "-") << "\n";
    }
    return 0;
}

int checkLevels(const Options& options, Streams streams) {
    std::vector<std::pair<int, Level>> levels;
    if (options.level || !options.levelFile.empty()) {
        levels.emplace_back(options.level.value_or(0), chosenLevel(options, nullptr));
    } else {
        int number = 0;
        for (const Level& level : allLevels()) levels.emplace_back(++number, level);
    }
    int bad = 0;
    for (const auto& [number, level] : levels) {
        if (stopRequested) return 0;
        std::vector<std::string> problems;
        std::optional<Replay> run;
        if (!options.runs.empty()) {
            char name[32];
            std::snprintf(name, sizeof name, "/level-%02d.replay", number);
            try {
                run = Replay::readFile(options.runs + name);
            } catch (const TextError& problem) {
                problems.push_back(std::string("no usable run: ") + problem.what());
            }
        }
        for (const std::string& problem : auditLevel(level, run ? &*run : nullptr, {}, &stopRequested)) problems.push_back(problem);
        if (stopRequested) return 0;
        streams.out << "level " << std::right << std::setw(2) << number << "  " << std::left << std::setw(20) << level.name << "  ";
        if (problems.empty()) {
            streams.out << "ok" << (run ? "  run " + timeText(run->result.value_or(0)) : "") << "\n";
        } else {
            ++bad;
            for (std::size_t i = 0; i < problems.size(); ++i) streams.out << (i > 0 ? "; " : "") << problems[i];
            streams.out << "\n";
        }
        streams.out.flush();
    }
    streams.out << levels.size() << (levels.size() == 1 ? " level, " : " levels, ") << bad << " with problems\n";
    return bad == 0 ? 0 : 1;
}

int calculateReplay(const Options& options, Streams streams) {
    const Replay replay = Replay::readFile(options.replay);
    const Level level = chosenLevel(options, &replay);
    Run run(level);
    Replay::Reader reader(replay);
    while (run.state() == Run::State::rolling) {
        if (stopRequested) return 0;
        const auto steering = reader.next();
        if (!steering) break;
        run.step(*steering);
    }
    const bool goal = run.state() == Run::State::goal;
    streams.out << "level " << replay.levelNumber << "  steps " << run.steps() << "  time " << timeText(run.steps()) << "  "
                << (goal ? "goal" : "not finished") << "\n";
    const std::optional<std::int64_t> result = goal ? std::optional(run.steps()) : std::nullopt;
    if (result != replay.result) {
        streams.err << "MarbleMarcher: the replay says " << (replay.result ? std::to_string(*replay.result) + " steps" : "not finished")
                    << ", the calculation gives another result\n";
        return 1;
    }
    return 0;
}

int renderPicture(const Options& options, Streams streams) {
    std::optional<Replay> replay;
    if (!options.replay.empty()) {
        replay = Replay::readFile(options.replay);
    }
    const Level level = chosenLevel(options, replay ? &*replay : nullptr);
    const int width = options.width > 0 ? options.width : 640;
    const int height = options.height > 0 ? options.height : 360;
    if (static_cast<std::int64_t>(width) * height > 8192 * 8192) {
        throw UsageError("the picture is too large: at most 8192x8192 points");
    }

    // Without a replay the marble lies where it starts, and the landscape has moved for that time.
    const auto steps = static_cast<std::int64_t>(std::floor(options.time.value_or(0) * stepsPerSecond + 0.5));
    Run run(level);
    std::uint16_t heading = level.startHeading();
    if (replay) {
        Replay::Reader reader(*replay);
        for (std::int64_t i = 0; i < steps && run.state() == Run::State::rolling && !stopRequested; ++i) {
            const auto steering = reader.next();
            if (!steering) break;
            run.step(*steering);
            heading = steering->heading;
        }
    }
    const Landscape land = level.shape.at(static_cast<real>(replay ? run.motion() : steps));
    Scene scene = sceneOf(level, land);
    Chase chase;
    chase.heading = heading / 65536.0;
    const Marble& marble = run.marble();
    const vec3 up = run.up();
    aim(scene, chaseView(Solid(land), marble.at, level.radius, up, levelled(marble.north, up), chase), width, height);
    scene.marbleAt = marble.at;
    scene.marbleX = run.rolled().x;
    scene.marbleY = run.rolled().y;
    scene.marbleZ = run.rolled().z;
    scene.flagWave = static_cast<real>(steps) * 0.09;
    const int threads = static_cast<int>(std::clamp(std::thread::hardware_concurrency(), 1u, 4u));
    const Picture picture = smoothPicture(scene, width, height, threads, &stopRequested);
    if (stopRequested) return 0;
    try {
        savePixmap(picture, options.render);
    } catch (const std::runtime_error& problem) {
        streams.err << "MarbleMarcher: " << problem.what() << "\n";
        return 1;
    }
    streams.out << "level " << (options.level ? *options.level : replay ? replay->levelNumber : 0) << "  " << width << "x" << height
                << "  " << options.render << "\n";
    return 0;
}

}  // namespace marble
