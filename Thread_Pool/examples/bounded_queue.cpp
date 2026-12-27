// A producer that is faster than the workers, a queue that slows it down, waiting for idle, and an early end.

#include <crew/pool.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <iostream>
#include <thread>

int main() {
    crew::Options options;
    options.threads = 2;
    options.capacity = 8;
    crew::Pool pool(options);

    std::atomic<int> processed{0};
    const auto process = [&processed] {
        std::this_thread::sleep_for(std::chrono::microseconds(200));
        ++processed;
    };

    std::size_t longest = 0;
    for (int i = 0; i < 500; ++i) {
        pool.post(process); // blocks while eight jobs are waiting
        longest = std::max(longest, pool.queued());
    }
    pool.wait_idle();
    std::cout << "processed: " << processed << ", never more than 8 waiting: " << (longest <= 8 ? "yes" : "no") << "\n";

    // A second batch that is not wanted any more after a moment.
    int accepted = 0;
    for (int i = 0; i < 100; ++i) accepted += pool.try_post(process) ? 1 : 0;
    const std::size_t discarded = pool.discard();
    const std::size_t finished = static_cast<std::size_t>(processed - 500);
    std::cout << "second batch: every accepted job was processed or discarded: "
              << (finished + discarded == static_cast<std::size_t>(accepted) ? "yes" : "no") << "\n";
    return processed >= 500 && longest <= 8 && finished + discarded == static_cast<std::size_t>(accepted) ? 0 : 1;
}
