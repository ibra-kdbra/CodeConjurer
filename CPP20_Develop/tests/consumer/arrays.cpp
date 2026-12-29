#include <kit/array.hpp>
#include <kit/iterate.hpp>
#include <kit/slice.hpp>
int main()
{
    int sum = -3;
    for (auto [position, value] : kit::enumerate(kit::growing_array<int>(1, 1)))
        sum += static_cast<int>(position) + value;
    return sum;
}
