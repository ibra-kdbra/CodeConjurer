// Measures the speed of the library. Not part of the test run.

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

#include "hailstone/number_text.hpp"
#include "hailstone/random_start.hpp"
#include "hailstone/scan.hpp"
#include "hailstone/trajectory.hpp"

namespace {

using hailstone::Natural;

// Best of three runs, in seconds.
template <class Work>
double best_time(Work work) {
    double best = 1e300;
    for (int run = 0; run < 3; ++run) {
        const auto begin = std::chrono::steady_clock::now();
        work();
        best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count());
    }
    return best;
}

const char* compiler() {
#if defined(__clang__)
    return "Clang " __clang_version__;
#elif defined(__GNUC__)
    return "GCC " __VERSION__;
#else
    return "unknown";
#endif
}

}  // namespace

int main(int argc, char** argv) {
    try {
        const unsigned processors = std::max(1U, std::thread::hardware_concurrency());
        const auto most_threads = static_cast<unsigned>(
            argc > 1 ? hailstone::parse_count(argv[1], 1, hailstone::max_scan_threads, "THREADS") : processors);
        std::printf("compiler    %s\nbuild type  %s\nprocessors  %u\nthreads     up to %u\nbest of three runs each\n\n",
                    compiler(), HAILSTONE_BUILD_TYPE, processors, most_threads);

        std::vector<unsigned> thread_counts;
        for (unsigned threads = 1; threads < most_threads; threads *= 2) thread_counts.push_back(threads);
        thread_counts.push_back(most_threads);
        const struct {
            const char* name;
            Natural from;
            std::uint64_t count;
        } ranges[] = {
            {"1 .. 10^7", 1, 10'000'000},
            {"10^12 .. + 10^7", 1'000'000'000'000, 10'000'000},
            {"2^70 .. + 10^6", Natural(1) << 70, 1'000'000},
        };
        for (const auto& range : ranges) {
            for (const unsigned threads : thread_counts) {
                hailstone::ScanOptions options;
                options.threads = threads;
                const double seconds =
                    best_time([&] { hailstone::scan(range.from, range.from + (range.count - 1), options); });
                std::printf("scan %-16s %2u thread%s  %8.4f s  %8.1f million starts/s\n", range.name, threads,
                            threads == 1 ? " " : "s", seconds, static_cast<double>(range.count) / seconds / 1e6);
            }
        }
        std::printf("\n");

        for (const std::uint64_t digits : {std::uint64_t{1000}, std::uint64_t{10000}}) {
            const Natural start = hailstone::random_start(digits, 1);
            hailstone::Summary summary;
            const double fast = best_time([&] { summary = hailstone::summarize(start); });
            const double walking = best_time([&] {
                hailstone::Walker walker(start);
                while (walker.advance()) {
                }
            });
            std::printf("%6llu digits, %llu steps: summarize %.4f s (%.1f million steps/s), Walker %.4f s (%.1f)\n",
                        static_cast<unsigned long long>(digits), static_cast<unsigned long long>(summary.steps), fast,
                        static_cast<double>(summary.steps) / fast / 1e6, walking,
                        static_cast<double>(summary.steps) / walking / 1e6);
        }
        std::printf("\n");

        const Natural large = hailstone::random_start(100'000, 1);
        std::string text;
        const double writing = best_time([&] { text = large.to_decimal(); });
        const double reading = best_time([&] {
            if (Natural::from_decimal(text) != large) std::abort();
        });
        std::printf("100000 digits: to decimal %.4f s, from decimal %.4f s\n", writing, reading);
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "hailstone-bench: error: %s\n", error.what());
        return 2;
    }
}
