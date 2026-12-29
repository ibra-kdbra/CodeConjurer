// The same class in two files and in a shared library: names, pointers and wrappers have to be the same.
#include "shape.h"

#include <cstdio>

static int failures = 0;

static void check(bool condition, char const* text)
{
    if (!condition) {
        std::printf("failed: %s\n", text);
        ++failures;
    }
}

static void compare(Findings const& here, Findings const& there)
{
    check(here.names == there.names, "names");
    check(here.twice == there.twice, "pointer to a static function");
    check(here.size == there.size, "pointer to a member function");
    check(here.number_of_shapes == there.number_of_shapes, "address of a static variable");
    check(here.functions == there.functions, "address of the list of functions");
    check(here.function_count == there.function_count, "number of functions");
    check(here.call_size == there.call_size, "wrapper");
    check(here.runtime_class == there.runtime_class, "description for the time when the program runs");
}

int main()
{
    Findings const here = find_out();
    check(here.names == "name number_of_shapes twice size size "
                        "content name number_of_shapes twice size size content name number_of_shapes twice size size "
                        "x y ",
          "names of the members");
    check(here.function_count == 9, "number of functions of Box<int>");
    compare(here, from_other_file());
    compare(here, from_library());
    Box<int> box;
    box.name = "four";
    check(here.functions[4].ErasedSig == "size()" && here.functions[4].Fn(&box) == 4, "call");
    std::printf("%d failure(s)\n", failures);
    return failures > 0 ? 1 : 0;
}
