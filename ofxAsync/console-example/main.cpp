// The abilities of the library without openFrameworks: progress, cancellation, errors, and many tasks whose results form
// a picture. The loop in untilFinished() stands for the frames of an application.
#include "background.h"

#include <atomic>
#include <chrono>
#include <complex>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

using namespace std::chrono_literals;

int countPrimes(int limit, std::atomic<int>& percent, const background::Token& token) {
    int count = 0;
    for (int n = 2; n < limit; ++n) {
        token.throwIfStopRequested();
        bool isPrime = true;
        for (int divisor = 2; divisor * divisor <= n && isPrime; ++divisor) isPrime = n % divisor != 0;
        count += isPrime ? 1 : 0;
        percent = static_cast<int>(100LL * (n + 1) / limit);
    }
    return count;
}

// One line of the Mandelbrot set.
std::string line(int row) {
    std::string text;
    for (int column = 0; column < 64; ++column) {
        const std::complex<double> c(-2.2 + column * 0.05, (row - 5) * 0.2);
        std::complex<double> z = 0;
        int steps = 0;
        while (steps < 50 && std::norm(z) < 4) {
            z = z * z + c;
            ++steps;
        }
        text += steps == 50 ? '#' : steps > 7 ? '+' : steps > 4 ? '.' : ' ';
    }
    return text.substr(0, text.find_last_not_of(' ') + 1);
}

// Calls `eachFrame` and runs callbacks until the variable is set by one of them.
template <typename Function>
void untilFinished(background::Pool& pool, const bool& finished, Function eachFrame) {
    while (!finished) {
        eachFrame();
        pool.dispatch();
        std::this_thread::sleep_for(1ms);
    }
}

}  // namespace

int main() {
    // Tasks refer to the first variables and callbacks to all, so these are declared before the pool: it is destroyed
    // first, and waits for its tasks.
    std::atomic<int> percent{0};
    int shown = 0;
    const auto showProgress = [&] {
        for (; percent >= shown + 25; shown += 25) std::cout << ' ' << shown + 25 << " %" << std::flush;
    };
    bool finished = false;
    std::vector<std::string> picture(11);
    std::size_t missing = picture.size();
    background::Pool pool(3);

    std::cout << "counting:";
    pool.submit([&percent](background::Token token) { return countPrimes(300000, percent, token); }, "counting")
        .onSuccess([&](int count) {
            showProgress();  // the last steps can have come after the look at the progress in this frame
            std::cout << "\nthere are " << count << " prime numbers below 300000\n";
            finished = true;
        });
    untilFinished(pool, finished, showProgress);

    finished = false;
    const auto endless = pool.submit([](background::Token token) {
        while (token.sleepFor(10ms)) {}
        token.throwIfStopRequested();
    }, "endless").onCancel([&] {
        std::cout << "the endless task was cancelled\n";
        finished = true;
    });
    endless.cancel();
    untilFinished(pool, finished, [] {});

    finished = false;
    pool.submit([]() -> int { throw std::runtime_error("the file does not exist"); }, "loading")
        .onFailure([&](std::exception_ptr error) {
            std::cout << "loading failed: " << background::messageOf(error) << '\n';
            finished = true;
        });
    untilFinished(pool, finished, [] {});

    finished = false;
    for (std::size_t row = 0; row < picture.size(); ++row)
        pool.submit([row] { return line(static_cast<int>(row)); }).onSuccess([&, row](std::string text) {
            picture[row] = std::move(text);
            finished = --missing == 0;
        });
    untilFinished(pool, finished, [] {});
    for (const std::string& text : picture) std::cout << text << '\n';
}
