/* Memory, text, lists, messages and small file helpers used by all other parts. */
#ifndef BASE_H
#define BASE_H

#ifndef _GNU_SOURCE
#define _GNU_SOURCE 1
#endif
#ifndef _DARWIN_C_SOURCE
#define _DARWIN_C_SOURCE 1
#endif

#include <stdbool.h>
#include <stddef.h>
#include <sys/stat.h>
#include <time.h>

#if defined(__GNUC__)
#define PRINTF_LIKE(text, values) __attribute__((format(printf, text, values)))
#define NEVER_RETURNS __attribute__((noreturn))
#else
#define PRINTF_LIKE(text, values)
#define NEVER_RETURNS
#endif

/*
 * This program lives for a few milliseconds and then becomes another program. Memory is therefore never given back:
 * every block is linked into one list, which also keeps leak checkers quiet about it.
 */
void *keep(size_t size);                              /* zeroed */
char *keep_bytes(const char *bytes, size_t size);     /* with a terminating zero */
char *keep_text(const char *text);
char *joined(const char *first, ...);                 /* concatenates up to a null pointer */
char *formatted(const char *format, ...) PRINTF_LIKE(1, 2);

struct buffer {
    char *data; /* always terminated once something was added */
    size_t size;
    size_t room;
};
void buffer_add(struct buffer *buffer, const void *bytes, size_t size);
void buffer_text(struct buffer *buffer, const char *text);

struct list {
    const char **item; /* one null pointer always follows the last item */
    size_t count;
    size_t room;
};
void list_add(struct list *list, const char *text);
void list_add_all(struct list *list, const struct list *more);

/* A set of texts. set_add() returns false if the text was already there. */
struct set {
    const char **slot;
    size_t room;
    size_t count;
};
bool set_add(struct set *set, const char *text);
bool set_has(const struct set *set, const char *text);

/* Messages of this program: one line on standard error that begins with "c: ". */
void say(const char *format, ...) PRINTF_LIKE(1, 2);
void warn(const char *format, ...) PRINTF_LIKE(1, 2);
void note(const char *format, ...) PRINTF_LIKE(1, 2); /* only with --verbose */
void fail(const char *format, ...) PRINTF_LIKE(1, 2) NEVER_RETURNS;
const char *reason(int error);                        /* text of an error number, first letter in lower case */
extern bool verbose;
extern void (*before_exit)(void);                     /* called once by fail() */

/* Paths. A directory part is "" for a plain name, otherwise it includes the slash. */
const char *base_name(const char *path);
char *directory_part(const char *path);
char *in_directory(const char *directory, const char *name);
bool starts_with(const char *text, const char *start);
bool ends_with(const char *text, const char *end);
bool is_absolute(const char *path);
bool exists(const char *path);

/* Reads a whole file. Returns false with errno set. A file larger than the limit gives EFBIG. */
bool read_file(const char *path, size_t limit, struct buffer *into);
bool read_descriptor(int descriptor, size_t limit, struct buffer *into);
bool write_all(int descriptor, const void *bytes, size_t size);

/* Removes a file or a directory with everything in it. Symbolic links are removed, not followed. */
bool remove_tree(const char *path);

struct timespec change_time(const struct stat *status);
struct timespec modification_time(const struct stat *status);
int compare_times(struct timespec a, struct timespec b);

#endif
