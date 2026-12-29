#include <kit/signal.hpp>
int main()
{
    int result = 1;
    kit::signal<int> event;
    const kit::subscription one = event.subscribe([&](int number) { result = number; });
    event.emit(0);
    return result;
}
