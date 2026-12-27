/* The output formats of the highlighter. */
#ifndef FORMATS_H
#define FORMATS_H

#include "tok/tok.h"

typedef struct output_options {
    const tok_language *language;
    const char *file; /* as given on the command line */
    bool colour;
    bool line_numbers;
} output_options;

/* Write errors show up in ferror(out). */
void write_ansi(const tok_list *list, const output_options *options, FILE *out);
void write_html(const tok_list *list, const output_options *options, FILE *out);
void write_json(const tok_list *list, const output_options *options, FILE *out);

#endif
