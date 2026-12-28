// Calls that no source line of the program shows: from a library, through a lambda, and out of an exception.
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <vector>

int byValue(const void* a, const void* b) {
    const int left = *static_cast<const int*>(a);
    const int right = *static_cast<const int*>(b);
    return left < right ? -1 : left > right;
}

void sort(int* values, std::size_t count) { std::qsort(values, count, sizeof *values, byValue); }

class Stock {
public:
    explicit Stock(std::vector<std::string> names) : names_(std::move(names)) {}
    const std::string& at(std::size_t index) const {
        if (index >= names_.size()) throw std::out_of_range("no such article");
        return names_[index];
    }

private:
    std::vector<std::string> names_;
};

int main() {
    int values[] = {30, 10, 20};
    sort(values, 3);
    const auto twice = [](int n) { return 2 * n; };
    std::printf("%d\n", twice(values[0]));

    const Stock stock({"nail", "hammer"});
    std::printf("%s\n", stock.at(1).c_str());
    try {
        std::printf("%s\n", stock.at(5).c_str());
    } catch (const std::out_of_range& error) {
        std::printf("%s\n", error.what());
    }
}
