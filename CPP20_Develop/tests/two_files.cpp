// The second source file of the program that includes all headers twice: everything in them must be allowed in several files.
#include "all_headers.hpp"

std::size_t use_after_macros();

int main()
{
    // "<c>[1; 2]Two (1)3"
    return use_after_macros() == 17 ? 0 : 1;
}
