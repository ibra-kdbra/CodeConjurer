#!/bin/sh
#if 0
exec "$(dirname -- "$0")/../c" "$0" "$@"
#endif
/*
 * The smallest example. The four lines above are for the shell: they start this file with the command "c" of the
 * checkout. After an installation one line is enough: #!/usr/bin/c
 */
#include <stdio.h>

int main(void)
{
    puts("Good day from C!");
    return 0;
}
