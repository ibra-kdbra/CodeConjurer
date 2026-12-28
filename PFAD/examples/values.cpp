// One argument of every kind.
#include <cstdio>
#include <string>
#include <vector>

struct Item { const char* name; int count; };
struct Node { int value; Node* next; };
enum class Kind { food = 1, tool = 2 };
enum Mode { read = 1, write = 2 };
union Either { int i; float f; };

int twice(int n) { return 2 * n; }

void numbers(short a, unsigned b, __int128 c, char d, unsigned char e, bool f) { std::printf("%d %u %d\n", a, b, d + e + f + int(c)); }
void fractions(float a, double b, long double c) { std::printf("%g %g %Lg\n", a, b, c); }
void names(Kind a, Kind b, Mode c) { std::printf("%d %d %d\n", int(a), int(b), c); }
void pointers(const char* a, const char* b, int* c, int* d, void* e, int (*f)(int)) { std::printf("%s%d%d%d%d\n", a, !b, *c, d != e, f(1)); }
void classes(const Item& a, Either b, int (&c)[3], Node* d, int Item::* e) { std::printf("%d %d %d %d\n", a.*e, b.i, c[0], d->value); }
void library(const std::string& a, const std::vector<int>& b) { std::printf("%s %zu\n", a.c_str(), b.size()); }

int main() {
    int one = 7;
    int three[] = {1, 2, 3};
    Node second{2, nullptr};
    Node first{1, &second};
    numbers(-7, 4000000000u, __int128{1} << 100, 'A', 200, true);
    fractions(0.1f, 1e100, 1.0L / 3);
    names(Kind::tool, Kind(7), Mode(read | write));
    pointers("a \"b\"\n", nullptr, &one, reinterpret_cast<int*>(16), &one, twice);
    classes({"nail", 5}, {1065353216}, three, &first, &Item::count);
    library("text", {1, 2, 3, 4, 5, 6, 7, 8, 9});
}
