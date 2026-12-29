#include <string>  // other text in front of the header must make no difference

struct Unrelated {
    int x;
};

#include "shape.h"

Findings from_other_file()
{
    static_assert(introspective::count<Shape> == 5);
    return find_out();
}
