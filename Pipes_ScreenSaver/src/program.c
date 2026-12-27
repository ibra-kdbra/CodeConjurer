#include "program.h"

#include <stdarg.h>
#include <stdio.h>

void complain(const char *format, ...)
{
    char message[1024];
    va_list values;

    va_start(values, format);
    if (vsnprintf(message, sizeof message, format, values) < 0)
        message[0] = '\0';
    va_end(values);
    /* If standard error is gone as well, there is nobody left to tell. */
    (void)fprintf(stderr, "%s: %s\n", PROGRAM_NAME, message);
}
