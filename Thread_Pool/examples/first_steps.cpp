// Submitting jobs, getting results, handling an exception, and a follow-up.

#include <crew/pool.hpp>

#include <future>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

int digit_sum(int number) {
    if (number < 0) throw std::invalid_argument("negative number: " + std::to_string(number));
    int sum = 0;
    for (; number > 0; number /= 10) sum += number % 10;
    return sum;
}

} // namespace

int main() {
    crew::Pool pool(4);

    std::future<int> sum = pool.submit(digit_sum, 9876);
    std::cout << "digit sum of 9876: " << sum.get() << "\n"; // get() waits for the result

    std::vector<std::future<int>> sums;
    for (int number : {12, -5, 345}) sums.push_back(pool.submit(digit_sum, number));
    pool.wait_idle(); // all jobs at once
    for (std::future<int>& future : sums) {
        try {
            const int result = future.get();
            std::cout << "another digit sum: " << result << "\n";
        } catch (const std::invalid_argument& error) {
            std::cout << "the job failed: " << error.what() << "\n";
        }
    }

    // The follow-up runs right after the job on the same thread, whether the job returned or threw.
    const auto report = [](const crew::Outcome<int>& outcome) {
        return outcome ? "result " + std::to_string(outcome.value()) : std::string("no result");
    };
    std::cout << pool.submit(crew::followed_by(digit_sum, report), 1234).get() << "\n";
    std::cout << pool.submit(crew::followed_by(digit_sum, report), -1).get() << "\n";
}
