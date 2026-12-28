#include <patternkit/signal.hpp>

#include <iostream>
#include <string>

int main() {
    patternkit::Signal<std::string, int> sold;  // what was sold, and how many

    int total = 0;
    const patternkit::Connection count = sold.connect([&total](const std::string&, int number) { total += number; });
    {
        const patternkit::Connection print = sold.connect(
            [](const std::string& thing, int number) { std::cout << number << " x " << thing << '\n'; });
        sold.emit("apple", 3);
    }  // the end of `print` disconnects its function
    sold.emit("pear", 2);
    std::cout << "total: " << total << '\n';
}
