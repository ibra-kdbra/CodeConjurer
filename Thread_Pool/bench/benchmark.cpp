// Compares the pool with other ways to run many pieces of work. Usage: crew_benchmark [repetitions]

#include <crew/pool.hpp>

#include <algorithm>
#include <atomic>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <future>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

namespace {

/// Real computation of a chosen length that the compiler cannot leave out: steps of a random number generator.
std::uint64_t compute(std::uint64_t seed, int steps) {
    std::uint64_t x = seed + 0x9E3779B97F4A7C15u;
    for (int i = 0; i < steps; ++i) {
        x ^= x << 13;
        x ^= x >> 7;
        x ^= x << 17;
    }
    return x;
}

int repetitions = 15;

/// Runs a variant several times and prints one line. Every variant returns a number that has to be the same.
void measure(const std::string& name, std::uint64_t expected, const std::function<std::uint64_t()>& variant) {
    std::vector<double> times;
    for (int i = 0; i < repetitions; ++i) {
        const auto begin = std::chrono::steady_clock::now();
        const std::uint64_t result = variant();
        const std::chrono::duration<double, std::milli> time = std::chrono::steady_clock::now() - begin;
        if (result != expected) {
            std::cerr << name << ": wrong result\n";
            std::exit(1);
        }
        times.push_back(time.count());
    }
    std::sort(times.begin(), times.end());
    std::cout << "  " << std::left << std::setw(28) << name << std::right << std::fixed << std::setprecision(2)
              << std::setw(10) << times[times.size() / 2] << std::setw(10) << times.front() << std::setw(10)
              << times.back() << "\n";
}

void heading(const std::string& text) {
    std::cout << "\n" << std::left << std::setw(30) << text << std::right << std::setw(10) << "median" << std::setw(10)
              << "fastest" << std::setw(10) << "slowest" << "  (ms)\n";
}

/// `count` jobs that each compute `steps` steps and add their result to a common sum.
void compare_jobs(crew::Pool& pool, int count, int steps) {
    std::uint64_t expected = 0;
    for (int i = 0; i < count; ++i) expected += compute(static_cast<std::uint64_t>(i), steps);

    measure("plain loop", expected, [&] {
        // The same atomic sum as the others, so that only the way to run the jobs differs.
        std::atomic<std::uint64_t> sum{0};
        for (int i = 0; i < count; ++i) sum += compute(static_cast<std::uint64_t>(i), steps);
        return sum.load();
    });
    measure("pool, parallel_for", expected, [&] {
        std::atomic<std::uint64_t> sum{0};
        pool.parallel_for(0, count, [&](int i) { sum += compute(static_cast<std::uint64_t>(i), steps); });
        return sum.load();
    });
    measure("pool, post and wait_idle", expected, [&] {
        std::atomic<std::uint64_t> sum{0};
        for (int i = 0; i < count; ++i)
            pool.post([&sum, i, steps] { sum += compute(static_cast<std::uint64_t>(i), steps); });
        pool.wait_idle();
        return sum.load();
    });
    measure("pool, submit and get", expected, [&] {
        std::vector<std::future<std::uint64_t>> futures;
        futures.reserve(static_cast<std::size_t>(count));
        for (int i = 0; i < count; ++i) futures.push_back(pool.submit(compute, i, steps));
        std::uint64_t sum = 0;
        for (auto& future : futures) sum += future.get();
        return sum;
    });
    // Not more threads at a time than the system surely allows.
    constexpr int at_once = 500;
    measure("std::async", expected, [&] {
        std::uint64_t sum = 0;
        std::vector<std::future<std::uint64_t>> futures;
        for (int first = 0; first < count; first += at_once) {
            futures.clear();
            for (int i = first; i < std::min(first + at_once, count); ++i)
                futures.push_back(std::async(std::launch::async, compute, i, steps));
            for (auto& future : futures) sum += future.get();
        }
        return sum;
    });
    measure("one std::thread per job", expected, [&] {
        std::atomic<std::uint64_t> sum{0};
        std::vector<std::thread> threads;
        for (int first = 0; first < count; first += at_once) {
            threads.clear();
            for (int i = first; i < std::min(first + at_once, count); ++i)
                threads.emplace_back([&sum, i, steps] { sum += compute(static_cast<std::uint64_t>(i), steps); });
            for (std::thread& thread : threads) thread.join();
        }
        return sum.load();
    });
}

void compare_sums(crew::Pool& pool, std::size_t length) {
    std::vector<std::uint32_t> values(length);
    for (std::size_t i = 0; i < length; ++i) values[i] = static_cast<std::uint32_t>(compute(i, 3));
    const auto part = [&](std::size_t first, std::size_t last) {
        return std::accumulate(values.begin() + static_cast<std::ptrdiff_t>(first),
                               values.begin() + static_cast<std::ptrdiff_t>(last), std::uint64_t{0});
    };
    const std::uint64_t expected = part(0, length);
    measure("plain loop", expected, [&] { return part(0, length); });
    measure("pool, parallel_blocks", expected, [&] {
        std::atomic<std::uint64_t> sum{0};
        pool.parallel_blocks(0, length, [&](std::size_t first, std::size_t last) { sum += part(first, last); });
        return sum.load();
    });
    measure("std::async, one per thread", expected, [&] {
        const std::size_t parts = pool.thread_count();
        std::vector<std::future<std::uint64_t>> futures;
        for (std::size_t i = 0; i < parts; ++i)
            futures.push_back(std::async(std::launch::async, part, length * i / parts, length * (i + 1) / parts));
        std::uint64_t sum = 0;
        for (auto& future : futures) sum += future.get();
        return sum;
    });
}

} // namespace

int main(int argc, char** argv) {
    bool understood = argc <= 2;
    if (argc == 2) {
        const char* const end = argv[1] + std::strlen(argv[1]);
        const auto [rest, error] = std::from_chars(argv[1], end, repetitions);
        understood = error == std::errc() && rest == end && repetitions >= 1 && repetitions <= 10000;
    }
    if (!understood) {
        std::cerr << "usage: crew_benchmark [repetitions]   (1 to 10000, default 15)\n";
        return 2;
    }
#if defined(__clang__)
    std::cout << "compiler: Clang " << __clang_version__ << "\n";
#elif defined(__GNUC__)
    std::cout << "compiler: GCC " << __VERSION__ << "\n";
#elif defined(_MSC_VER)
    std::cout << "compiler: MSVC " << _MSC_VER << "\n";
#endif
#ifndef __OPTIMIZE__
#ifndef _MSC_VER
    std::cout << "warning: compiled without optimization\n";
#endif
#endif
    crew::Pool pool;
    std::cout << "hardware threads: " << std::thread::hardware_concurrency() << ", pool: " << pool.thread_count()
              << " threads\nrepetitions: " << repetitions << "\n";

    heading("20000 jobs of a few ns");
    compare_jobs(pool, 20000, 2);
    heading("5000 jobs of a few us");
    compare_jobs(pool, 5000, 2000);
    heading("sum of 50 million numbers");
    compare_sums(pool, 50'000'000);
}
