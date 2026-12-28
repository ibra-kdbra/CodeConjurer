#include <cstdio>
#include <string>

struct Item { const char* name; int count; double price; };
enum class Kind { food = 1, tool = 2 };

namespace shop {
double total(const Item& item, float discount) { return item.count * item.price * (1 - discount); }
int digits(long n, int base = 10) { return n < 0 ? digits(-n, base) : n < base ? 1 : 1 + digits(n / base, base); }
void print(Kind kind, const char* text, double* sum) { std::printf("%d %s %.2f\n", int(kind), text, *sum); }
}

int main() {
  Item nail{"nail\n5 cm", 100, 0.05};
  double sum = shop::total(nail, 0.5f);
  shop::print(Kind::tool, nail.name, &sum);
  return shop::digits(-42);
}
