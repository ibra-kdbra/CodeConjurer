/* Reads the lists of files that compilers and linkers write. */
#ifndef MAKEFILE_H
#define MAKEFILE_H

#include "base.h"

/* "target: file file ..." as GCC, Clang and the GNU assembler write it. False if it is not such a list. */
bool read_make_rule(const struct buffer *text, struct list *files);

/* The same from a linker: one name per line without quoting, followed by more rules that say nothing. */
bool read_linker_rule(const struct buffer *text, struct list *files);

/* Lines of the form "->  name" that TCC prints with -vv, with more blanks for files that are included deeper. */
bool read_arrow_lines(const struct buffer *text, struct list *files);

#endif
