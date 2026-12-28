#include <algorithm>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "arguments.hpp"
#include "output.hpp"
#include "version.hpp"

namespace {

using namespace verlet;
using namespace verlet::apps;

struct Row {
    std::uint64_t discs = 0;
    std::uint64_t threads = 0;
    std::uint64_t steps = 0;
    double median_ms = 0.0;  // per step
    double lowest_ms = 0.0;
    double highest_ms = 0.0;
    std::optional<double> speed_up;  // needs a row with one thread
    std::uint64_t checksum = 0;

    double discs_per_second() const { return 1000.0 * static_cast<double>(discs) / median_ms; }
};

void print_help() {
    std::cout << "Usage: verlet-bench [options]\n"
                 "Measures how long a step takes while a block of discs collapses in a box twice its area.\n\n"
                 "  --discs N,N,...     default 2000,10000,40000\n"
                 "  --threads N,N,...   default 1,2,4,... up to the number of processors\n"
                 "  --seconds S         simulated time that is measured, default 1\n"
                 "  --warm-up S         simulated time before that, default 2\n"
                 "  --csv FILE|-        write the table as CSV; with '-' the table itself goes to standard error\n"
                 "  --help, --version\n"
                 "Exit status: 0 success, 1 the run failed or two checksums differ, 2 wrong usage.\n";
}

SceneOptions scene_with(std::uint64_t discs) {
    SceneOptions options = scene_defaults(SceneKind::block);
    options.discs = discs;
    // Side lengths 3 : 2, half of the box covered by discs; at least large enough for a few.
    const double area = 2.0 * 0.7854 * static_cast<double>(std::max<std::uint64_t>(discs, 10));
    options.settings.width = std::ceil(std::sqrt(1.5 * area));
    options.settings.height = std::ceil(std::sqrt(area / 1.5));
    return options;
}

Row measure(std::uint64_t discs, std::uint64_t threads, long long warm_up_frames, long long frames) {
    TaskPool pool(static_cast<unsigned>(threads));
    Scene scene(scene_with(discs), pool);
    for (long long i = 0; i < warm_up_frames; ++i) scene.advance_frame();

    const int steps_per_frame = scene.options().settings.steps_per_frame;
    std::vector<double> times;
    for (long long i = 0; i < frames; ++i) {
        const auto start = std::chrono::steady_clock::now();
        scene.advance_frame();
        const std::chrono::duration<double, std::milli> time = std::chrono::steady_clock::now() - start;
        times.push_back(time.count() / steps_per_frame);
    }
    std::sort(times.begin(), times.end());
    Row row;
    row.discs = discs;
    row.threads = threads;
    row.steps = static_cast<std::uint64_t>(frames) * static_cast<std::uint64_t>(steps_per_frame);
    row.median_ms = 0.5 * (times[times.size() / 2] + times[(times.size() - 1) / 2]);
    row.lowest_ms = times.front();
    row.highest_ms = times.back();
    row.checksum = scene.world().checksum();
    return row;
}

void print_table_row(std::ostream& out, const Row& row) {
    out << std::setw(9) << std::to_string(row.discs) << std::setw(9) << std::to_string(row.threads) << std::setw(8)
        << std::to_string(row.steps) << std::setw(11) << rounded_text(row.median_ms, 3) << std::setw(10)
        << rounded_text(row.lowest_ms, 3) << std::setw(10) << rounded_text(row.highest_ms, 3) << std::setw(13)
        << rounded_text(row.discs_per_second() / 1e6, 2) << std::setw(10)
        << (row.speed_up ? rounded_text(*row.speed_up, 2) : "-") << "  " << checksum_text(row.checksum) << '\n';
}

void print_csv_row(std::ostream& out, const Row& row) {
    out << std::to_string(row.discs) << ',' << std::to_string(row.threads) << ',' << std::to_string(row.steps) << ','
        << number_text(row.median_ms) << ',' << number_text(row.lowest_ms) << ',' << number_text(row.highest_ms) << ','
        << number_text(row.discs_per_second()) << ',' << (row.speed_up ? number_text(*row.speed_up) : "") << ','
        << checksum_text(row.checksum) << '\n';
}

int bench(Arguments& arguments) {
    const unsigned processors = TaskPool::hardware_threads();
    std::vector<std::uint64_t> disc_counts = {2000, 10000, 40000};
    std::vector<std::uint64_t> thread_counts;
    for (unsigned threads = 1; threads < processors; threads *= 2) thread_counts.push_back(threads);
    thread_counts.push_back(processors);
    double seconds = 1.0;
    double warm_up = 2.0;
    std::optional<std::string> csv_name;
    while (const std::optional<std::string> option = arguments.next()) {
        if (*option == "--discs") {
            disc_counts = parse_integer_list(*option, arguments.value(), 1, World::max_discs);
        } else if (*option == "--threads") {
            thread_counts = parse_integer_list(*option, arguments.value(), 1, TaskPool::max_threads);
        } else if (*option == "--seconds") {
            seconds = parse_number(*option, arguments.value(), 0.001, 10000);
        } else if (*option == "--warm-up") {
            warm_up = parse_number(*option, arguments.value(), 0, 10000);
        } else if (*option == "--csv") {
            csv_name = arguments.value();
        } else if (*option == "--help") {
            print_help();
            return exit_ok;
        } else if (*option == "--version") {
            std::cout << "verlet-bench " << version << '\n';
            return exit_ok;
        } else {
            throw UsageError("unknown option '" + *option + "'");
        }
    }

    std::optional<OutputFile> csv;
    if (csv_name) csv.emplace(*csv_name);
    std::ostream& table = csv && csv->is_standard_output() ? std::cerr : std::cout;

    table << "processors: " << std::to_string(processors) << '\n';
    if (*std::max_element(thread_counts.begin(), thread_counts.end()) > processors) {
        std::cerr << "verlet-bench: warning: more threads than processors, they have to take turns\n";
    }
    table << "    discs  threads   steps  median ms    lowest   highest  million/s*  speed-up  checksum\n";
    if (csv) {
        csv->stream() << "discs,threads,steps,median_ms_per_step,lowest_ms_per_step,highest_ms_per_step,"
                         "discs_per_second,speed_up,checksum\n";
    }

    const double frame_seconds = scene_with(1).settings.frame_seconds;
    const long long frames = std::max(1LL, std::llround(seconds / frame_seconds));
    const long long warm_up_frames = std::llround(warm_up / frame_seconds);
    bool same = true;
    for (const std::uint64_t discs : disc_counts) {
        std::vector<Row> rows;
        for (const std::uint64_t threads : thread_counts) {
            rows.push_back(measure(discs, threads, warm_up_frames, frames));
        }
        const auto single = std::find_if(rows.begin(), rows.end(), [](const Row& row) { return row.threads == 1; });
        for (Row& row : rows) {
            if (single != rows.end()) row.speed_up = single->median_ms / row.median_ms;
            same = same && row.checksum == rows.front().checksum;
            print_table_row(table, row);
            if (csv) print_csv_row(csv->stream(), row);
        }
        table.flush();
    }
    table << "* discs moved by one step per second, in millions\n";
    if (csv) csv->finish();
    if (!table.flush()) throw std::runtime_error("cannot write the table");
    if (!same) throw std::runtime_error("the checksums of runs with the same number of discs differ");
    return exit_ok;
}

}  // namespace

int main(int argc, char** argv) { return run_program("verlet-bench", bench, argc, argv); }
