#include "platform.h"

#include "report.h"
#include "text.h"

#include <stdarg.h>
#include <string.h>

static void print_line(struct report *r, const char *path, const char *format, va_list arguments)
{
    struct buf line = {0};

    buf_str(&line, PROGRAM_NAME ": ");
    if (path != NULL) {
        text_add_visible(&line, path, strlen(path));
        buf_str(&line, ": ");
    }
    fputs(buf_text(&line), r->out);
    vfprintf(r->out, format, arguments);
    fputc('\n', r->out);
    fflush(r->out);
    buf_free(&line);
}

void report_problem(struct report *r, const char *path, const char *format, ...)
{
    va_list arguments;

    r->problems++;
    va_start(arguments, format);
    print_line(r, path, format, arguments);
    va_end(arguments);
}

void report_note(struct report *r, const char *path, const char *format, ...)
{
    va_list arguments;

    va_start(arguments, format);
    print_line(r, path, format, arguments);
    va_end(arguments);
}

void report_detail(struct report *r, int level, const char *path, const char *format, ...)
{
    va_list arguments;

    if (r->verbosity < level)
        return;
    va_start(arguments, format);
    print_line(r, path, format, arguments);
    va_end(arguments);
}
