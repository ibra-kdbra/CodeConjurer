#include "arguments.h"
#include "command_list.h"
#include "failure.h"
#include "files.h"
#include "interrupt.h"
#include "network.h"
#include "numbers.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <iostream>

namespace ai2048 {

namespace {

// Found by short training runs with many connected groups of six cells: one after the other, the group was added that
// raised the points the most.
const char* const default_tuples = "ponlkg,pokjie,ponljf,ponkhg,pokgfc";
constexpr int default_values = 12;

std::string right(const std::string& text, std::size_t width)
{
    return std::string(text.size() < width ? width - text.size() : 0, ' ') + text;
}

} // namespace

int train_command(const Words& words)
{
    using Clock = std::chrono::steady_clock;
    const Arguments arguments(words,
                              {"--out", "--games", "--rate", "--tuples", "--values", "--resume", "--save-every",
                               "--seed", "--memory"},
                              {"--force"});
    arguments.expect_words(0, 0, "");
    const std::optional<std::string> path = arguments.text("--out");
    if (!path)
        throw WrongUse("--out FILE is missing");
    const long long games = arguments.whole("--games", 30000, 1, 1000000000);
    const double rate = arguments.real("--rate", 0.25, 0.000001, 1);
    const long long save_every = arguments.whole("--save-every", 0, 1, 1000000000);
    const auto memory = static_cast<int>(arguments.whole("--memory", default_memory, smallest_memory, largest_memory));
    const std::optional<std::string> old_model = arguments.text("--resume");
    if (old_model && (arguments.has("--tuples") || arguments.has("--values")))
        throw WrongUse("--resume takes the tuples and tile values from the file");

    std::error_code error;
    const bool same_file = old_model && std::filesystem::equivalent(*path, *old_model, error);
    if (std::filesystem::is_regular_file(*path, error) && !same_file && !arguments.has("--force"))
        throw FileFailure(*path + " is already there; --force replaces it");
    const std::uint64_t seed = arguments.seed(1);
    Network network = old_model ? Network::read(*old_model, memory)
                                : Network(shape_of(arguments.text("--tuples").value_or(default_tuples),
                                                   static_cast<int>(arguments.whole("--values", default_values, 2, 16))),
                                          memory);
    NewFile{*path}; // a place that cannot be written is noticed before the work

    std::cout << "tuples " << network.shape().tuples_text() << ", " << network.shape().tile_values << " tile values, "
              << network.shape().weight_count() << " weights, " << fixed_number(static_cast<double>(network.shape().bytes()) / 1048576, 1)
              << " MB\n"
              << "seed " << seed << ", rate " << short_number(rate, 6) << "\n\n"
              << "     games  mean score    2048    4096  games per second\n"
              << std::flush;
    watch_interrupts();
    Trainer trainer(network, rate, seed);
    const long long step = std::max(1LL, games / 20);
    const auto line = [&](long long done, long long count, std::uint64_t points, long long with_2048,
                          long long with_4096, double seconds) {
        const auto share = [&](long long part) {
            return right(fixed_number(100.0 * static_cast<double>(part) / static_cast<double>(count), 1) + " %", 8);
        };
        std::cout << right(std::to_string(done), 10)
                  << right(fixed_number(static_cast<double>(points) / static_cast<double>(count), 0), 12)
                  << share(with_2048) << share(with_4096)
                  << right(fixed_number(static_cast<double>(count) / std::max(seconds, 1e-9), 1), 18) << "\n"
                  << std::flush;
    };
    std::uint64_t points = 0;
    long long with_2048 = 0, with_4096 = 0, count = 0, done = 0;
    Clock::time_point start = Clock::now();
    while (done < games && !interrupted) {
        const Trainer::Game game = trainer.play();
        ++done;
        ++count;
        points += game.points;
        with_2048 += game.largest >= 11;
        with_4096 += game.largest >= 12;
        if (count == step || done == games || interrupted) {
            line(done, count, points, with_2048, with_4096, std::chrono::duration<double>(Clock::now() - start).count());
            points = 0;
            with_2048 = with_4096 = count = 0;
            start = Clock::now();
        }
        if (save_every > 0 && done % save_every == 0 && done < games)
            network.write(*path);
    }
    network.write(*path);
    std::cout << "\nwritten to " << *path << "\n";
    if (!interrupted)
        return 0;
    std::cerr << "ai2048: ended early, after " << done << " of " << games << " games\n";
    return interrupted_status();
}

int model_command(const Words& words)
{
    const Arguments arguments(words, {"--memory"}, {});
    arguments.expect_words(2, 2, "\"info\" or the name of the file");
    if (arguments.words()[0] != "info")
        throw WrongUse("\"model " + arguments.words()[0] + "\" does not exist; there is \"model info FILE\"");
    const auto memory = static_cast<int>(arguments.whole("--memory", default_memory, smallest_memory, largest_memory));
    const Network network = Network::read(arguments.words()[1], memory);
    const NetworkShape& shape = network.shape();
    std::uint64_t used = 0;
    float least = 0, most = 0;
    for (const float weight : network.weights()) {
        used += weight != 0;
        least = std::min(least, weight);
        most = std::max(most, weight);
    }
    std::cout << shape.tuples.size() << " tuples of " << shape.tuples.front().size() << " cells, " << shape.tile_values
              << " tile values\n"
              << shape.tuples_text() << "\n\n";
    // The cells of each tuple as numbers in a small board.
    for (std::size_t from = 0; from < shape.tuples.size(); from += 8) {
        const std::size_t to = std::min(from + 8, shape.tuples.size());
        for (int row = 3; row >= 0; --row) {
            std::string text = " ";
            for (std::size_t t = from; t < to; ++t) {
                for (int column = 3; column >= 0; --column) {
                    const std::vector<int>& cells = shape.tuples[t];
                    const auto found = std::find(cells.begin(), cells.end(), 4 * row + column);
                    text += found == cells.end() ? std::string(" .") : " " + std::to_string(found - cells.begin() + 1);
                }
                text += "   ";
            }
            std::cout << text.substr(0, text.find_last_not_of(' ') + 1) << "\n";
        }
        std::cout << "\n";
    }
    std::cout << shape.weight_count() << " weights, " << fixed_number(static_cast<double>(shape.bytes()) / 1048576, 1)
              << " MB in memory\n"
              << used << " are not 0, from " << fixed_number(least, 2) << " to " << fixed_number(most, 2) << "\n";
    return 0;
}

} // namespace ai2048
