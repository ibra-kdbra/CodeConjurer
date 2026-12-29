/* What this program has to know about the options of compilers and about the names of files. */
#ifndef OPTIONS_H
#define OPTIONS_H

#include "base.h"

enum option_use {
    USE_ALWAYS,   /* for compiling and for linking */
    USE_LINK,     /* only for linking; Clang complains about it when it compiles */
    USE_LANGUAGE, /* -x: the language of the files behind it */
    USE_REFUSED,  /* there would be no program to run */
    USE_LOST      /* the program would write next to the object file, in a directory that no longer exists */
};

struct option {
    enum option_use use;
    bool separate;     /* the next word belongs to it */
    bool searches;     /* its value is a directory in which headers or libraries are looked for, or a file */
    size_t value_at;   /* where the value starts within the same word; 0 if there is none */
};

struct option classify_option(const char *word);

enum file_kind {
    FILE_C,            /* .c, or no extension */
    FILE_CXX,
    FILE_OTHER_SOURCE, /* compiled by its own rules: assembler, preprocessed or Objective C files */
    FILE_OTHER_CXX,    /* the same, but the set of files becomes C++ */
    FILE_HEADER,
    FILE_LINK,         /* objects and libraries */
    FILE_UNKNOWN
};

enum file_kind classify_file(const char *path);

bool language_is_cxx(const char *language);

#endif
