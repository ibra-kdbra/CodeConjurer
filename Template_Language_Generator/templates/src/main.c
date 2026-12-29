{{#c}}
{{#executable}}
{{#has_license}}
/* SPDX-License-Identifier: {{license_id}} */
{{/has_license}}
/* {{title|c_comment}}{{#description}}: {{description|c_comment}}{{/description}} */
#include "greeting.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char *argv[])
{
    const char *name = argc > 1 ? argv[1] : "world";
    char text[200];

    if (argc > 2) {
        fputs("usage: {{file_name}} [NAME | --version]\n", stderr);
        return 2;
    }

    if (strcmp(name, "--version") == 0) {
        puts("{{title|c_string}} " {{macro_prefix}}VERSION);
    } else if ({{function_prefix}}greeting(text, sizeof text, name) == 0) {
        puts(text);
    } else {
        fputs("{{file_name}}: the name is empty or too long\n", stderr);
        return EXIT_FAILURE;
    }

    /* A full disk or a closed pipe is noticed here at the latest. */
    if (fflush(stdout) != 0 || ferror(stdout)) {
        perror("{{file_name}}");
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
{{/executable}}
{{/c}}
