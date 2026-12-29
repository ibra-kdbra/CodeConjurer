{{#c}}
{{#library}}
{{#has_license}}
/* SPDX-License-Identifier: {{license_id}} */
{{/has_license}}
#include "{{identifier}}/{{identifier}}.h"

int {{function_prefix}}mean(const double *values, size_t count, double *result)
{
    double mean = 0.0;
    size_t i;

    if (values == NULL || result == NULL || count == 0)
        return -1;

    /* A mean that is corrected with each value does not overflow like a sum. */
    for (i = 0; i < count; i++)
        mean += (values[i] - mean) / (double)(i + 1);

    *result = mean;
    return 0;
}
{{/library}}
{{/c}}
