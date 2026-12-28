#include <patternkit/lazy.hpp>

#include <iostream>
#include <numeric>
#include <vector>

int main() {
    int calls = 0;
    patternkit::Lazy<std::vector<int>> table([&calls] {
        ++calls;
        std::vector<int> numbers(1000);
        std::iota(numbers.begin(), numbers.end(), 1);
        return numbers;
    });
    std::cout << "created: " << (table.created() ? "yes" : "no") << '\n';
    std::cout << "last number: " << table->back() << ", first number: " << table->front() << '\n';
    std::cout << "calls: " << calls << '\n';
}
