// Counts prime numbers with a parallel loop and compares the answer with a serial loop.

#include <crew/pool.hpp>

#include <atomic>
#include <iostream>

namespace {

bool is_prime(int number) {
    if (number < 2) return false;
    for (int divisor = 2; divisor <= number / divisor; ++divisor)
        if (number % divisor == 0) return false;
    return true;
}

int count_primes(int first, int last) {
    int count = 0;
    for (int number = first; number < last; ++number) count += is_prime(number) ? 1 : 0;
    return count;
}

} // namespace

int main() {
    constexpr int end = 1'000'000;
    const int serial = count_primes(0, end);

    crew::Pool pool;
    std::atomic<int> parallel{0};
    // Whole blocks: every block counts on its own and touches the shared number only once.
    pool.parallel_blocks(0, end, [&](int first, int last) { parallel += count_primes(first, last); });

    std::cout << "prime numbers below " << end << ": " << serial << " (serial), " << parallel << " (parallel)\n";
    return serial == parallel ? 0 : 1;
}
