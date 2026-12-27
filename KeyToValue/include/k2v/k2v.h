/*
 * k2v - read, change and write K2V ("key to value") configuration files.
 *
 * A file is parsed once into a document. Lookups, changes and writing work on
 * the document. The library never prints, never ends the process and keeps no
 * global state.
 *
 * Threads: different documents may be used at the same time without locking.
 * Functions that take a "const k2v_doc *" may be called for the same document
 * from several threads, as long as no thread changes or releases it.
 */
#ifndef K2V_K2V_H
#define K2V_K2V_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#if defined(__GNUC__)
#define K2V_API __attribute__((visibility("default")))
#else
#define K2V_API
#endif

#define K2V_VERSION "1.0.0"

#ifdef __cplusplus
extern "C" {
#endif

/* A parsed document. */
typedef struct k2v_doc k2v_doc;

/* Result of a call. A call that fails leaves its output parameters and the
 * document unchanged; functions that create something set it to NULL. */
typedef enum k2v_status {
    K2V_OK = 0,
    K2V_ERR_ARGUMENT = 1,        /* a required pointer is NULL, or an unknown value */
    K2V_ERR_MEMORY = 2,          /* out of memory, or a size that cannot be represented */
    K2V_ERR_NO_KEY = 3,          /* the key is not in the document */
    K2V_ERR_KIND = 4,            /* an array was read as a scalar, or the reverse */
    K2V_ERR_NOT_NUMBER = 5,      /* the text is not a number of the wanted form */
    K2V_ERR_NOT_BOOL = 6,        /* the text is neither "true" nor "false" */
    K2V_ERR_RANGE = 7,           /* the number does not fit the wanted type */
    K2V_ERR_INDEX = 8,           /* the array has no item with this index */
    K2V_ERR_BAD_KEY = 9,         /* the key cannot be written to a file */
    K2V_ERR_BAD_TEXT = 10,       /* the value cannot be written as raw text */
    K2V_ERR_EMPTY_ITEM = 11,     /* arrays cannot hold empty items */
    K2V_ERR_SYNTAX = 12,         /* strict loading met a malformed line */
    K2V_ERR_FILE_MISSING = 13,   /* no such file */
    K2V_ERR_FILE_ACCESS = 14,    /* no permission */
    K2V_ERR_FILE_DIRECTORY = 15, /* the path names a directory */
    K2V_ERR_FILE_OPEN = 16,      /* the file could not be opened for another reason */
    K2V_ERR_FILE_READ = 17,      /* reading failed */
    K2V_ERR_FILE_WRITE = 18,     /* writing, flushing or renaming failed */
    K2V_ERR_SIZE = 19            /* the text is longer than k2v_options.max_size */
} k2v_status;

/* One-line English text for a status. Never NULL. */
K2V_API const char *k2v_status_text(k2v_status status);

/* The version of the library that is linked, for example "1.0.0". */
K2V_API const char *k2v_version(void);

/* ---- Memory ------------------------------------------------------------ */

/*
 * Allocation function supplied by the caller. It behaves like realloc():
 * block == NULL asks for a new block, size == 0 releases the block (the result
 * is ignored), and NULL means that no memory is available. New blocks must be
 * aligned like those of malloc().
 */
typedef struct k2v_allocator {
    void *(*resize)(void *context, void *block, size_t size);
    void *context;
} k2v_allocator;

/* Releases memory returned by k2v_copy_string(), k2v_copy_strings(),
 * k2v_get_decoded() and k2v_write(). NULL is allowed. The document may be gone
 * already; a caller's allocator must still work. */
K2V_API void k2v_free(void *memory);

/* ---- Diagnostics ------------------------------------------------------- */

typedef enum k2v_severity { K2V_WARNING = 1, K2V_ERROR = 2 } k2v_severity;

/* What is wrong with a line. The numbers are stable. */
typedef enum k2v_issue {
    K2V_ISSUE_NONE = 0,
    K2V_ISSUE_NO_EQUALS = 1,       /* junk            first non-space character */
    K2V_ISSUE_EMPTY_KEY = 2,       /* ="x"            the = */
    K2V_ISSUE_QUOTE_IN_KEY = 3,    /* a"b="1"         the quote */
    K2V_ISSUE_NO_VALUE = 4,        /* a=              end of the line */
    K2V_ISSUE_UNQUOTED_VALUE = 5,  /* a=1             first character of the value */
    K2V_ISSUE_OPEN_STRING = 6,     /* a="x            the opening quote */
    K2V_ISSUE_TRAILING_TEXT = 7,   /* a="1" # c       first unexpected character */
    K2V_ISSUE_OPEN_ARRAY = 8,      /* a=["1"          end of the line */
    K2V_ISSUE_UNQUOTED_ITEM = 9,   /* a=[1]           first unexpected character */
    K2V_ISSUE_NO_COMMA = 10,       /* a=["a" "b"]     the second item */
    K2V_ISSUE_EMPTY_ITEM = 11,     /* a=["a","","b"]  the item */
    K2V_ISSUE_EXTRA_COMMA = 12,    /* a=["a",]        the comma */
    K2V_ISSUE_NESTED_ARRAY = 13,   /* a=[["1"]]       the inner [ */
    K2V_ISSUE_NUL_BYTE = 14,       /*                 the NUL byte */
    K2V_ISSUE_REPEATED_KEY = 15,   /* warning         the key of the later entry */
    K2V_ISSUE_TAB_AT_KEY_EDGE = 16, /* warning         the tab */
    K2V_ISSUE_ESCAPED_SPACE = 17   /* a\ ="1"         the backslash */
} k2v_issue;

typedef struct k2v_diagnostic {
    k2v_severity severity;
    k2v_issue issue;
    size_t line;       /* from 1 */
    size_t column;     /* from 1, in bytes; a byte order mark is not counted */
    size_t first_line; /* K2V_ISSUE_REPEATED_KEY: line of the entry in force, else 0 */
} k2v_diagnostic;

/*
 * Writes the message of a diagnostic to buffer, always zero-terminated if
 * capacity is not 0, and returns its full length, like snprintf(). The message
 * is one line, does not contain the position and never quotes the file.
 */
K2V_API size_t k2v_diagnostic_text(const k2v_diagnostic *diagnostic, char *buffer, size_t capacity);

/* What went wrong while loading. */
typedef struct k2v_error {
    k2v_status status;
    int system_error;          /* errno of a file error, else 0 */
    k2v_diagnostic diagnostic; /* set for K2V_ERR_SYNTAX */
} k2v_error;

/* ---- Creating, loading and releasing ------------------------------------ */

typedef struct k2v_options {
    /* false: malformed lines are kept, reported and otherwise ignored.
     * true: the first malformed line makes loading fail with K2V_ERR_SYNTAX. */
    bool strict;
    const k2v_allocator *allocator; /* NULL: realloc() and free(); copied */
    /* Longer texts are refused with K2V_ERR_SIZE, files after reading this many
     * bytes. 0: no limit; input that never ends then takes all memory. */
    size_t max_size;
} k2v_options;

/* In all of these, options and error may be NULL, and options may be all 0.
 * *doc is NULL on failure. */

/* An empty document. */
K2V_API k2v_status k2v_new(const k2v_options *options, k2v_doc **doc);

/* From memory. The buffer is copied; data may be NULL if size is 0. */
K2V_API k2v_status k2v_load(const void *data, size_t size, const k2v_options *options,
                            k2v_doc **doc, k2v_error *error);

/* From a path. Pipes and files that grow while being read are fine. */
K2V_API k2v_status k2v_load_file(const char *path, const k2v_options *options, k2v_doc **doc,
                                 k2v_error *error);

/* From an open file descriptor up to its end. It is not closed. */
K2V_API k2v_status k2v_load_fd(int fd, const k2v_options *options, k2v_doc **doc,
                               k2v_error *error);

/* Releases a document. NULL is allowed. */
K2V_API void k2v_doc_free(k2v_doc *doc);

/* Diagnostics found while loading, by line. Changes do not update them. */
K2V_API size_t k2v_diagnostic_count(const k2v_doc *doc);
K2V_API k2v_status k2v_diagnostic_at(const k2v_doc *doc, size_t index, k2v_diagnostic *diagnostic);

/* ---- Looking at keys ---------------------------------------------------- */

typedef enum k2v_kind { K2V_SCALAR = 1, K2V_ARRAY = 2 } k2v_kind;

/* Number of different keys. */
K2V_API size_t k2v_key_count(const k2v_doc *doc);
K2V_API bool k2v_has(const k2v_doc *doc, const char *key);
K2V_API k2v_status k2v_get_kind(const k2v_doc *doc, const char *key, k2v_kind *kind);

/* Number of items of an array. */
K2V_API k2v_status k2v_get_count(const k2v_doc *doc, const char *key, size_t *count);

/* Line of the entry in the text the document stands for now, from 1. Takes
 * constant time until an entry is removed, after that time linear in the
 * number of entries. */
K2V_API k2v_status k2v_get_line(const k2v_doc *doc, const char *key, size_t *line);

/*
 * All keys in file order:
 *
 *     k2v_cursor cursor = K2V_CURSOR_INIT;
 *     k2v_entry entry;
 *     while (k2v_next(doc, &cursor, &entry)) { ... }
 *
 * The document must not be changed during the loop.
 */
typedef struct k2v_cursor {
    const void *position;
    size_t line;
    bool started;
} k2v_cursor;
#define K2V_CURSOR_INIT { NULL, 0, false }

typedef struct k2v_entry {
    const char *key;
    k2v_kind kind;
    const char *value; /* raw text of a scalar, NULL for an array */
    size_t count;      /* items of an array, 0 for a scalar */
    size_t line;
} k2v_entry;
K2V_API bool k2v_next(const k2v_doc *doc, k2v_cursor *cursor, k2v_entry *entry);

/* ---- Reading values ----------------------------------------------------- */

/*
 * Text is returned raw: exactly the bytes between the quotes, backslashes
 * included. It is zero-terminated, belongs to the document and stays valid
 * until the document is changed or released. length may be NULL.
 * k2v_get_item() looks the key up on each call; for all items of a long array
 * k2v_get_strings() is faster.
 */
K2V_API k2v_status k2v_get_string(const k2v_doc *doc, const char *key, const char **text,
                                  size_t *length);
K2V_API k2v_status k2v_get_item(const k2v_doc *doc, const char *key, size_t index,
                                const char **text, size_t *length);
K2V_API k2v_status k2v_get_int(const k2v_doc *doc, const char *key, int *value);
K2V_API k2v_status k2v_get_int64(const k2v_doc *doc, const char *key, int64_t *value);
K2V_API k2v_status k2v_get_double(const k2v_doc *doc, const char *key, double *value);
K2V_API k2v_status k2v_get_bool(const k2v_doc *doc, const char *key, bool *value);

/* The same with a default that is returned on any failure. */
K2V_API const char *k2v_string_or(const k2v_doc *doc, const char *key, const char *fallback);
K2V_API int k2v_int_or(const k2v_doc *doc, const char *key, int fallback);
K2V_API int64_t k2v_int64_or(const k2v_doc *doc, const char *key, int64_t fallback);
K2V_API double k2v_double_or(const k2v_doc *doc, const char *key, double fallback);
K2V_API bool k2v_bool_or(const k2v_doc *doc, const char *key, bool fallback);

/*
 * Arrays into storage of the caller. The first min(capacity, *count) items are
 * converted and written; *count is the number of items in the array, so
 * *count > capacity means that some are missing. With capacity 0, items may be
 * NULL. If an item cannot be converted, nothing is written and *bad_index
 * (which may be NULL) is its index.
 */
K2V_API k2v_status k2v_get_strings(const k2v_doc *doc, const char *key, const char **items,
                                   size_t capacity, size_t *count);
K2V_API k2v_status k2v_get_ints(const k2v_doc *doc, const char *key, int *items, size_t capacity,
                                size_t *count, size_t *bad_index);
K2V_API k2v_status k2v_get_int64s(const k2v_doc *doc, const char *key, int64_t *items,
                                  size_t capacity, size_t *count, size_t *bad_index);
K2V_API k2v_status k2v_get_doubles(const k2v_doc *doc, const char *key, double *items,
                                   size_t capacity, size_t *count, size_t *bad_index);

/*
 * The same with a default. Return the number of items written, never more than
 * capacity. On any failure the first min(capacity, fallback_count) items of
 * fallback are written.
 */
K2V_API size_t k2v_strings_or(const k2v_doc *doc, const char *key, const char **items,
                              size_t capacity, const char *const *fallback, size_t fallback_count);
K2V_API size_t k2v_ints_or(const k2v_doc *doc, const char *key, int *items, size_t capacity,
                           const int *fallback, size_t fallback_count);
K2V_API size_t k2v_int64s_or(const k2v_doc *doc, const char *key, int64_t *items, size_t capacity,
                             const int64_t *fallback, size_t fallback_count);
K2V_API size_t k2v_doubles_or(const k2v_doc *doc, const char *key, double *items, size_t capacity,
                              const double *fallback, size_t fallback_count);

/* Copies that outlive the document. Release each with one k2v_free(); the
 * strings of k2v_copy_strings() live in the same block as the list. */
K2V_API k2v_status k2v_copy_string(const k2v_doc *doc, const char *key, char **copy);
K2V_API k2v_status k2v_copy_strings(const k2v_doc *doc, const char *key, char ***copies,
                                    size_t *count);

/*
 * The conversions used by the getters, for single items and other text.
 * Integer: spaces, sign, decimal digits, spaces. Floating point: decimal with
 * optional fraction and exponent, hexadecimal, inf or nan, always with "." and
 * independent of the locale. Boolean: exactly true or false.
 */
K2V_API k2v_status k2v_parse_int64(const char *text, int64_t *value);
K2V_API k2v_status k2v_parse_double(const char *text, double *value);
K2V_API k2v_status k2v_parse_bool(const char *text, bool *value);

/* ---- Escapes ------------------------------------------------------------ */

/*
 * k2v_decode() replaces \\ \" \n \r \t by the characters meant and leaves any
 * other pair alone. k2v_encode() is the inverse and makes any text without NUL
 * storable. Both work like snprintf(): they return the full length of the
 * result and write at most capacity bytes including the final zero byte.
 * Decoded text is never longer than the raw text, encoded text at most twice
 * as long as the plain one.
 */
K2V_API size_t k2v_decode(const char *raw, size_t length, char *buffer, size_t capacity);
K2V_API size_t k2v_encode(const char *text, size_t length, char *buffer, size_t capacity);

/* A decoded copy of a scalar; release it with k2v_free(). length may be NULL. */
K2V_API k2v_status k2v_get_decoded(const k2v_doc *doc, const char *key, char **text,
                                   size_t *length);

/* ---- Changing ------------------------------------------------------------ */

/*
 * Setting an existing key replaces the bytes of its value in place; a new key
 * is appended as a line of its own. What could not be read back with an equal
 * value is refused and the document stays as it was.
 */

/* raw is stored as it is and must be properly escaped (K2V_ERR_BAD_TEXT). */
K2V_API k2v_status k2v_set_string(k2v_doc *doc, const char *key, const char *raw);
/* Escapes text first, so that every string can be stored. */
K2V_API k2v_status k2v_set_encoded(k2v_doc *doc, const char *key, const char *text);
K2V_API k2v_status k2v_set_int64(k2v_doc *doc, const char *key, int64_t value);
/* Written with the fewest digits that read back as the same value. */
K2V_API k2v_status k2v_set_double(k2v_doc *doc, const char *key, double value);
K2V_API k2v_status k2v_set_bool(k2v_doc *doc, const char *key, bool value);
/* Arrays; items may be NULL if count is 0. */
K2V_API k2v_status k2v_set_strings(k2v_doc *doc, const char *key, const char *const *items,
                                   size_t count);
K2V_API k2v_status k2v_set_ints(k2v_doc *doc, const char *key, const int *items, size_t count);
K2V_API k2v_status k2v_set_int64s(k2v_doc *doc, const char *key, const int64_t *items,
                                  size_t count);
K2V_API k2v_status k2v_set_doubles(k2v_doc *doc, const char *key, const double *items,
                                   size_t count);

/* Removes every entry with this key, repeated ones included. removed may be NULL. */
K2V_API k2v_status k2v_remove(k2v_doc *doc, const char *key, size_t *removed);

/* Appends a comment, one "# ..." line for each line of text. */
K2V_API k2v_status k2v_add_comment(k2v_doc *doc, const char *text);

/* ---- Writing ------------------------------------------------------------- */

/* The text of the document, zero-terminated. The text itself can contain NUL
 * bytes if malformed lines had some, so use length. Release it with
 * k2v_free(). length may be NULL. */
K2V_API k2v_status k2v_write(const k2v_doc *doc, char **text, size_t *length);

/*
 * Writes the document to a new file next to path, flushes it and renames it
 * over path, so that the old content survives any failure. Permission bits are
 * kept, owner and group as far as the system allows it. Symbolic links are
 * followed, a file without write permission is refused. If path is a device or
 * a pipe it is written directly; like any write() to a pipe this can raise
 * SIGPIPE. system_error (may be NULL) receives errno on failure.
 */
K2V_API k2v_status k2v_save_file(const k2v_doc *doc, const char *path, int *system_error);

#ifdef __cplusplus
}
#endif

#endif
