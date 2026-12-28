#include <cmath>
#include <filesystem>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <system_error>

#include "arguments.hpp"
#include "output.hpp"
#include "version.hpp"

namespace {

using namespace verlet;
using namespace verlet::apps;

constexpr double longest_run = 100000.0;  // seconds

/// Refuses two names of one ordinary file, also through links. Names of files that do not exist are fine.
void require_two_files(const std::optional<std::string>& a, const std::optional<std::string>& b) {
    std::error_code ignored;
    if (a && b && std::filesystem::is_regular_file(*a, ignored) && std::filesystem::equivalent(*a, *b, ignored)) {
        throw UsageError("'" + *a + "' and '" + *b + "' are the same file");
    }
}

void print_help() {
    std::cout << "Usage: verlet-run [options]\n"
                 "Lets discs fall and pile up in a box, without a window, and reports the result.\n\n"
              << SceneArguments::help()
              << "Run:\n"
                 "  --seconds S         simulated time, default 10, rounded to whole frames of 1/60 s\n"
                 "Output:\n"
                 "  --state FILE|-      write the last position and velocity of every disc as CSV\n"
                 "  --stats FILE|-      write one CSV row per frame\n"
                 "  --checksum          print nothing but the checksum of the last state\n"
                 "  --quiet             no report\n"
                 "  --help, --version\n"
                 "'-' means standard output; the report then goes to standard error.\n"
                 "Exit status: 0 success, 1 the run failed, 2 wrong usage.\n";
}

int run(Arguments& arguments) {
    SceneArguments scene_arguments;
    double seconds = 10.0;
    std::optional<std::string> state_name;
    std::optional<std::string> stats_name;
    bool only_checksum = false;
    bool quiet = false;
    while (const std::optional<std::string> option = arguments.next()) {
        if (scene_arguments.take(*option, arguments)) continue;
        if (*option == "--seconds") {
            seconds = parse_number(*option, arguments.value(), 0, longest_run);
        } else if (*option == "--state") {
            state_name = arguments.value();
        } else if (*option == "--stats") {
            stats_name = arguments.value();
        } else if (*option == "--checksum") {
            only_checksum = true;
        } else if (*option == "--quiet") {
            quiet = true;
        } else if (*option == "--help") {
            print_help();
            return exit_ok;
        } else if (*option == "--version") {
            std::cout << "verlet-run " << version << '\n';
            return exit_ok;
        } else {
            throw UsageError("unknown option '" + *option + "'");
        }
    }
    if (state_name && state_name == stats_name) {
        throw UsageError("--state and --stats cannot both go to '" + *state_name + "'");
    }
    const bool output_is_csv = state_name == "-" || stats_name == "-";

    TaskPool pool(scene_arguments.threads());
    std::optional<Scene> made;
    try {
        made.emplace(scene_arguments.options(), pool);
    } catch (const std::invalid_argument& error) {
        throw UsageError(error.what());
    }
    Scene& scene = *made;

    // Open the files first: nobody wants to hear about a wrong name after a long calculation. Opening empties a file,
    // so compare the names before. Two names for one new file can only be recognised after.
    require_two_files(state_name, stats_name);
    std::optional<OutputFile> state_file;
    std::optional<OutputFile> stats_file;
    if (state_name) state_file.emplace(*state_name);
    if (stats_name) stats_file.emplace(*stats_name);
    require_two_files(state_name, stats_name);

    if (stats_file) write_stats_header(stats_file->stream());
    const long long frames = std::llround(seconds / scene.options().settings.frame_seconds);
    for (long long frame = 0; frame < frames; ++frame) {
        scene.advance_frame();
        if (stats_file) {
            write_stats_row(stats_file->stream(), scene.world());
            if (!stats_file->stream()) stats_file->finish();  // reports the error now, not after the whole run
        }
    }
    if (stats_file) stats_file->finish();
    if (state_file) {
        write_state(state_file->stream(), scene.world());
        state_file->finish();
    }

    std::ostream& report = output_is_csv ? std::cerr : std::cout;
    if (only_checksum) {
        report << checksum_text(scene.world().checksum()) << '\n';
    } else if (!quiet) {
        write_report(report, scene, pool.size());
    }
    if (!report.flush()) throw std::runtime_error("cannot write the report");
    if (const std::string warning = speed_warning(scene.world()); !warning.empty()) {
        std::cerr << "verlet-run: " << warning << '\n';
    }
    return exit_ok;
}

}  // namespace

int main(int argc, char** argv) { return run_program("verlet-run", run, argc, argv); }
