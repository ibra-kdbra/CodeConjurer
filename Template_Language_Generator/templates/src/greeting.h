{{#c}}
{{#executable}}
{{#has_license}}
/* SPDX-License-Identifier: {{license_id}} */
{{/has_license}}
#ifndef {{macro_prefix}}GREETING_H
#define {{macro_prefix}}GREETING_H

#include <stddef.h>

/*
 * Writes "Hello, NAME!" to buffer, which has room for size bytes.
 * Returns 0, or -1 if the name is empty or the text does not fit. In that case
 * the buffer holds an empty string.
 */
int {{function_prefix}}greeting(char *buffer, size_t size, const char *name);

#endif
{{/executable}}
{{/c}}
