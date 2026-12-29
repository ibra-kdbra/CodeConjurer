#include <introspective.h>
struct Point : introspective::Introspective<Point> { MemDecl(x, int) = 1; MemDecl(y, int) = 2; };
int main() { return introspective::count<Point> == 2 && introspective::member_named<Point, "y">().get(Point()) == 2 ? 0 : 1; }
