{{#c}}
{{#executable}}
{{#has_license}}
/* SPDX-License-Identifier: {{license_id}} */
{{/has_license}}
#include "greeting.h"

#include <stdio.h>

int {{function_prefix}}greeting(char *buffer, size_t size, const char *name)
{
    int length;

    if (buffer == NULL || size == 0)
        return -1;
    buffer[0] = '\0';
    if (name == NULL || name[0] == '\0')
        return -1;

    length = snprintf(buffer, size, "Hello, %s!", name);
    if (length < 0 || (size_t)length >= size) {
        buffer[0] = '\0';
        return -1;
    }
    return 0;
}
{{/executable}}
{{/c}}
