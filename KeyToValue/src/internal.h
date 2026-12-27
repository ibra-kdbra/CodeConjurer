/* Declarations shared by the source files of the library. Not installed. */
#ifndef K2V_INTERNAL_H
#define K2V_INTERNAL_H

#include "k2v/k2v.h"

/*
 * All symbols of a static library are visible to the linker. The prefix keeps
 * the internal ones from clashing with functions of the program or of another
 * library. The test "symbols" finds names that are missing here.
 */
#define document_adopt   k2v_private_document_adopt
#define document_find    k2v_private_document_find
#define document_put     k2v_private_document_put
#define format_double    k2v_private_format_double
#define format_int64     k2v_private_format_int64
#define index_find       k2v_private_index_find
#define index_free       k2v_private_index_free
#define index_init       k2v_private_index_init
#define index_insert     k2v_private_index_insert
#define index_remove     k2v_private_index_remove
#define index_replace    k2v_private_index_replace
#define index_reserve    k2v_private_index_reserve
#define line_next_quoted k2v_private_line_next_quoted
#define line_scan        k2v_private_line_scan
#define memory_allocator k2v_private_memory_allocator
#define memory_new_copy  k2v_private_memory_new_copy
#define memory_release   k2v_private_memory_release
#define memory_resize    k2v_private_memory_resize
#define size_add         k2v_private_size_add
#define size_add_product k2v_private_size_add_product

/* A piece of text that need not be zero-terminated. */
typedef struct piece {
    const char *text;
    size_t length;
} piece;

/* ---- memory.c ---- */

bool size_add(size_t *sum, size_t more);
bool size_add_product(size_t *sum, size_t a, size_t b);

k2v_allocator memory_allocator(const k2v_options *options);
void *memory_resize(const k2v_allocator *a, void *block, size_t size);
void memory_release(const k2v_allocator *a, void *block);

/* A block for k2v_free(): it remembers the allocator it came from. */
void *memory_new_copy(const k2v_allocator *a, size_t size);

/* ---- line.c ---- */

typedef enum line_type { LINE_BLANK, LINE_COMMENT, LINE_ENTRY, LINE_BAD } line_type;

/* The parts of one line, as offsets from its start. */
typedef struct line_parts {
    line_type type;
    size_t key_start, key_length;
    size_t value_start, value_length; /* quotes or brackets included */
    k2v_kind kind;
    size_t count;    /* items; 1 for a scalar */
    k2v_issue issue; /* LINE_BAD: what is wrong, */
    size_t issue_at; /* and where */
    bool tab_at_edge;
    size_t tab_at;
} line_parts;

/* text excludes the line ending. */
void line_scan(const char *text, size_t length, line_parts *parts);

/* Next quoted text at or after *at in a well-formed value; moves *at past it. */
piece line_next_quoted(const char *text, size_t *at);

/* ---- index.c ---- */

/*
 * Keys to entries, as a crit-bit tree: a branch holds the position of a bit in
 * which the keys below it differ; they agree in all bytes before it. The cost
 * of a lookup is bounded by the length of the key alone, whatever the other
 * keys are, so a file cannot be crafted to make lookups slow, and no random
 * seed is needed.
 */
typedef struct node node;

typedef struct tree_link {
    node *leaf;    /* NULL if this is a branch */
    size_t branch; /* index in key_index.branches */
} tree_link;

typedef struct tree_branch {
    tree_link child[2];
    node *any;   /* some entry below; all of them share the first "byte" bytes */
    size_t byte; /* position of the byte that decides, */
    unsigned char mask; /* and the bit in it */
} tree_branch;

typedef struct key_index {
    tree_branch *branches;
    size_t used, capacity;
    size_t spare; /* head of the list of unused branches, linked by .byte */
    tree_link root;
    size_t count;
} key_index;

#define NO_BRANCH ((size_t)-1)

void index_init(key_index *index);
void index_free(key_index *index, const k2v_allocator *a);
/* Makes room so that the next index_insert() cannot fail. */
bool index_reserve(key_index *index, const k2v_allocator *a);
node *index_find(const key_index *index, const char *key, size_t length);
/* The key must not be present yet. */
void index_insert(key_index *index, node *entry);
/* Puts "by" in the place of an entry with the same key. */
void index_replace(key_index *index, const node *entry, node *by);
void index_remove(key_index *index, const node *entry);

/* ---- document.c ---- */

typedef enum line_end { END_NONE = 0, END_LF = 1, END_CRLF = 2 } line_end;

/*
 * A document is a list of nodes that together hold every byte of the file.
 * A node is either one entry or a run of lines that are kept as they are:
 * comments, blank lines and malformed ones.
 */
struct node {
    node *previous, *next;
    const char *text; /* without the last line ending */
    size_t length;
    line_end end;
    bool is_entry;
    size_t line;  /* number of the first line; see k2v_doc.lines_moved */
    size_t lines; /* 1 for an entry */

    /* The rest is for entries. key and items are zero-terminated copies. */
    k2v_kind kind;
    const char *key;
    size_t key_length;
    size_t value_start, value_length;
    piece *items; /* the value of a scalar is its only item */
    size_t count;
    bool repeated;   /* an earlier entry has the same key */
    node *same_next; /* later entries with this key */
    node *same_last; /* first entry only, while loading: end of that list */
};

struct k2v_doc {
    k2v_allocator allocator;
    char *source; /* the loaded text; nodes point into it */
    bool has_bom;
    line_end default_end;
    node *first, *last;
    size_t line_count;
    bool lines_moved; /* an entry was removed, node.line is out of date */
    key_index keys;
    k2v_diagnostic *diagnostics;
    size_t diagnostic_count, diagnostic_capacity;
};

/* Like k2v_load(), but the document takes over text, also on failure. */
k2v_status document_adopt(const k2v_allocator *a, char *text, size_t size, bool strict,
                          k2v_doc **doc, k2v_error *error);

node *document_find(const k2v_doc *doc, const char *key);

/* Sets a key from raw texts. Nothing in doc changes on failure. */
k2v_status document_put(k2v_doc *doc, const char *key, k2v_kind kind, const piece *items,
                        size_t count);

/* ---- convert.c ---- */

/* Enough for any int64_t or double, with the zero byte. */
#define NUMBER_SIZE 32

size_t format_int64(int64_t value, char out[NUMBER_SIZE]);
k2v_status format_double(double value, char out[NUMBER_SIZE], size_t *length);

#endif
