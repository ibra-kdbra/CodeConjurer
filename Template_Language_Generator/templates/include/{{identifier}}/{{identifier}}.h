{{#c}}
{{#library}}
{{#has_license}}
/* SPDX-License-Identifier: {{license_id}} */
{{/has_license}}
/* {{title|c_comment}}{{#description}}: {{description|c_comment}}{{/description}} */
#ifndef {{macro_prefix}}H
#define {{macro_prefix}}H

#include <stddef.h>

/* Marks what a shared library shows to its users; everything else stays hidden. */
#if defined(__GNUC__)
#define {{macro_prefix}}API __attribute__((visibility("default")))
#else
#define {{macro_prefix}}API
#endif

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Stores the arithmetic mean of count values in *result.
 * Returns 0, or -1 if a pointer is null or count is 0. *result is unchanged then.
 */
{{macro_prefix}}API int {{function_prefix}}mean(const double *values, size_t count, double *result);

#ifdef __cplusplus
}
#endif

#endif
{{/library}}
{{/c}}
