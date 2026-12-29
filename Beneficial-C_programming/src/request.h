/* Turns the command line and the environment into a list of things to compile and to link. */
#ifndef REQUEST_H
#define REQUEST_H

#include "base.h"

enum item_kind {
    ITEM_OPTION, /* `text`, and `value` if the option has a second word */
    ITEM_SOURCE,
    ITEM_INPUT   /* an object or a library that only the linker sees */
};

struct item {
    enum item_kind kind;
    const char *text;
    const char *value;
    bool link_only;       /* option: not for the compiler proper */

    /* The rest is for ITEM_SOURCE. */
    const char *language; /* for -x, or null to let the extension decide */
    bool language_stated; /* the user has chosen it with -x */
    bool has_first_line;  /* begins with "#!" */
    bool has_mark;        /* begins with a byte order mark */
    bool irregular;       /* a pipe or a device: can be read only once, `content` has it all */
    struct buffer content;
};

struct request {
    const char *name;        /* argv[0] of the program */
    char **arguments;        /* the program's own arguments, ends with a null pointer */
    struct item *item;
    size_t count;
    size_t room;
    size_t sources;
    bool cxx;

    struct list compiler;    /* the command, its own options behind it */
    const char *executable;  /* where the command was found */
    bool add_cxx_library;    /* a C compiler has to do the work of a C++ compiler */
    struct list tools;       /* every program file named in the command */
};

/* `count` words, the first one is the file or the text with several words. Does not return if anything is wrong. */
void read_request(struct request *request, char **words, int count);

/* What stands behind the name of the interpreter in the first line, or null if the file has no such line. */
char *interpreter_words(const char *path);

/* The program file that a command name stands for, or null. */
char *find_program(const char *command);

#endif
