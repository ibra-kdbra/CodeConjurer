#!/bin/sh
#if 0
exec "$(dirname -- "$0")/../c" "$0" "$@"
#endif
// The same in C++: the extension of the file is enough to choose the compiler.
#include <iostream>

int main()
{
    std::cout << "Good day from C++!\n";
    return 0;
}
