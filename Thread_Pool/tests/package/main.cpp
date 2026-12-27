#include <crew/pool.hpp>

#include <iostream>

int main() {
    crew::Pool pool(2);
    std::cout << pool.submit([] { return 6 * 7; }).get() << "\n";
}
