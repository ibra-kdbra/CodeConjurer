/*
 * Page templates.
 *
 * A template is checked completely when it is read, so writing a page cannot fail. It is stored as a flat list
 * of steps; nesting costs no stack, and lists cannot be nested, so the size of a page is at most proportional
 * to the size of the template times the number of entries.
 */
#ifndef TEMPLATE_H
#define TEMPLATE_H

#include "mem.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

/* How deep sections may be nested. */
#define TEMPLATE_MAX_DEPTH 64

enum kind { KIND_WEB, KIND_GOPHER, KIND_COUNT };

struct template;

/* Where and why a template was rejected. Lines and columns start at 1; columns count bytes. */
struct template_error {
    size_t line;
    size_t column;
    struct buf reason;
};

struct page_entry {
    const char *name;
    bool is_dir;
    uint64_t size;
    time_t modified;
    char type; /* Gopher item type */
};

/* Everything a page can show. */
struct page {
    const char *title;
    const char *path; /* starts and ends with '/' */
    const char *host;
    const char *port;
    const struct page_entry *entries; /* directories first, then files */
    size_t dir_count;
    size_t file_count;
};

/* Returns NULL and fills in `error` if the text is not a valid template. */
struct template *template_parse(enum kind kind, const char *text, size_t length, struct template_error *error);
void template_free(struct template *t);
void template_render(const struct template *t, const struct page *page, struct buf *out);

/* The templates that are used if none is given. */
const char *template_builtin(enum kind kind);

/* "index.xhtml" or "index.gph". */
const char *page_file_name(enum kind kind);

#endif
