#include <kit/generator.hpp>
kit::generator<int> two()
{
    co_yield 1;
    co_yield 2;
}
int main()
{
    int sum = -3;
    for (int each : two())
        sum += each;
    return sum;
}
