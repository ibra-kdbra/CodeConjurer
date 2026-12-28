// Pairs of functions that calculate the same thing with words and by hand. codegen.py compares the machine code.
#include <opword/opword.hpp>

using namespace opword::words;

extern "C" {

bool word_values(int x) { return x <is> 1 or 3; }
bool hand_values(int x) { return x == 1 || x == 3; }

bool word_set(int x) { return x <is> one_of(10, 200, 3000); }
bool hand_set(int x) { return x == 10 || x == 200 || x == 3000; }

bool word_chain(int x) { return 1 <lt>= x <lt> 100; }
bool hand_chain(int x) { return 1 <= x && x < 100; }

int word_power() { return 7 /xx/ 5; }
int hand_power() { return 16807; }

double word_over(int a, int b) { return a /over/ b; }
double hand_over(int a, int b) { return static_cast<double>(a) / static_cast<double>(b); }

bool word_in(int const (&list)[4], int x) { return x <in> list; }
bool hand_in(int const (&list)[4], int x)
{
    for (int const v : list)
        if (x == v)
            return true;
    return false;
}

int word_choice(int x)
{
    return match(x) |when| 1 |then| [] { return 50; } |when| 2 |then| [] { return 60; } |otherwise| [] { return 7; };
}
int hand_choice(int x) { return x == 1 ? 50 : x == 2 ? 60 : 7; }

bool word_pointer(int const* p) { return p <is_not> nullptr and *p <gt> 3; }
bool hand_pointer(int const* p) { return p != nullptr && *p > 3; }

}  // extern "C"
