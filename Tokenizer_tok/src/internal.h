/* Declarations shared by the source files of the library. Not installed. */
#ifndef TOK_INTERNAL_H
#define TOK_INTERNAL_H

#include "tok/tok.h"

#include <stdint.h>

/*
 * All symbols of a static library are visible to the linker. The prefix keeps
 * the internal ones from clashing with functions of the program or of another
 * library. The test "symbols" finds names that are missing here.
 */
#define language_c          tok_private_language_c
#define language_cpp        tok_private_language_cpp
#define language_javascript tok_private_language_javascript
#define language_python     tok_private_language_python
#define literal_find        tok_private_literal_find
#define machine_free        tok_private_machine_free
#define machine_new         tok_private_machine_new
#define memory_allocator    tok_private_memory_allocator
#define memory_grow         tok_private_memory_grow
#define memory_new_copy     tok_private_memory_new_copy
#define memory_release      tok_private_memory_release
#define memory_resize       tok_private_memory_resize
#define pattern_free        tok_private_pattern_free
#define pattern_match       tok_private_pattern_match
#define pattern_match_all   tok_private_pattern_match_all
#define pattern_new         tok_private_pattern_new
#define position_advance    tok_private_position_advance
#define position_mark       tok_private_position_mark
#define position_start      tok_private_position_start
#define problem_text        tok_private_problem_text
#define size_add            tok_private_size_add
#define size_add_product    tok_private_size_add_product
#define word_find           tok_private_word_find

#define NONE ((size_t)-1)

/* The byte order mark of UTF-8. */
#define BOM "\xEF\xBB\xBF"
enum { BOM_LENGTH = 3 };

/* ---- memory.c ---- */

bool size_add(size_t *sum, size_t more);
bool size_add_product(size_t *sum, size_t a, size_t b);

tok_allocator memory_allocator(const tok_allocator *wanted);
void *memory_resize(const tok_allocator *a, void *block, size_t size);
void memory_release(const tok_allocator *a, void *block);

/* Makes room for one more item in an array that doubles its capacity. Returns
 * the array, which may have moved, or NULL. */
void *memory_grow(const tok_allocator *a, void *items, size_t used, size_t *capacity,
                  size_t item_size);

/* A block for tok_free(): it remembers the allocator it came from. */
void *memory_new_copy(const tok_allocator *a, size_t size);

/* ---- pattern.c ---- */

typedef struct byte_set {
    uint32_t bits[8];
} byte_set;

static inline bool byte_set_has(const byte_set *set, unsigned char c)
{
    return (set->bits[c >> 5] >> (c & 31) & 1) != 0;
}

static inline void byte_set_add(byte_set *set, unsigned char c)
{
    set->bits[c >> 5] |= (uint32_t)1 << (c & 31);
}

typedef struct instruction instruction;

/*
 * A pattern as a program for a simulated nondeterministic machine: all ways to
 * match are followed at the same time, in order of preference. So the time is
 * bounded by the bytes looked at times the size of the program, whatever the
 * pattern is.
 */
typedef struct pattern {
    instruction *code;
    size_t size;
    byte_set *sets;
    size_t set_count;
    byte_set first; /* bytes a match can start with */
} pattern;

/* Working memory for matching, one per tokenizer run. */
typedef struct machine {
    uint32_t *memory;
    size_t capacity; /* largest program it has room for */
} machine;

/* Compiles text. On a mistake sets reason and position in error. */
tok_status pattern_new(const tok_allocator *a, const char *text, bool ignore_case, pattern *out,
                       tok_rule_error *error);
void pattern_free(const tok_allocator *a, pattern *p);

bool machine_new(const tok_allocator *a, size_t capacity, machine *m);
void machine_free(const tok_allocator *a, machine *m);

/* Length of the match at text[at], or NONE. Never reads beyond size. */
size_t pattern_match(const pattern *p, machine *m, const char *text, size_t size, size_t at);
/* Does the pattern match all of text? */
bool pattern_match_all(const pattern *p, machine *m, const char *text, size_t size);

/* ---- rules.c ---- */

/* Classes of bytes. */
enum {
    IS_SPACE = 1,
    IS_BREAK = 2,     /* CR and LF */
    STARTS_NAME = 4,
    IN_NAME = 8,
    MARKS_NAME = 16,
    MAYBE_NUMBER = 32,
    MAYBE_PATTERN = 64
};

/* A text to be found at a position. */
typedef struct literal {
    const char *text;
    size_t length;
    size_t order;         /* index in its group */
    const void *rule;     /* the rule it belongs to */
    const pattern *unless; /* does not count if this matches behind it */
    tok_type type;
    bool ignore_case;     /* text is in lower case then */
    bool whole_name;      /* its last character must end a name */
    bool start_only;      /* counts only as the very first text */
} literal;

/* Literals sorted by first byte (in lower case) and falling length. */
typedef struct literal_table {
    literal *items;
    size_t count;
    size_t first[257]; /* items for byte b: first[b] up to first[b + 1] */
} literal_table;

/* What a listed name means. */
enum { WORD_IS_VALUE = 1, WORD_CONTROLS = 2, WORD_OPENS_BLOCK = 4 };

typedef struct word {
    const char *text; /* in lower case if names ignore case */
    size_t length;
    size_t order; /* of equal words the first one counts */
    tok_type type;
    unsigned meaning;
} word;

typedef struct number_rule {
    pattern pattern, valid;
    bool has_valid;
} number_rule;

typedef struct pattern_rule {
    pattern pattern;
    tok_type type;
} pattern_rule;

typedef struct arena_block arena_block;

struct tok_rules {
    tok_allocator allocator;
    arena_block *blocks; /* everything below except the patterns' programs */
    size_t block_left;   /* unused bytes at the end of the newest block */

    unsigned char classes[256];
    literal_table comments;   /* rule: tok_comment_rule */
    literal_table directives; /* rule: tok_directive_rule */
    literal_table openings;   /* prefix and opening mark; rule: tok_string_rule */
    literal_table symbols;    /* operators and separators */
    tok_comment_rule *comment_rules;
    tok_directive_rule *directive_rules;
    tok_string_rule *string_rules;

    word *words; /* sorted by length and text */
    size_t word_count;
    pattern_rule *patterns;
    size_t pattern_count;
    number_rule *numbers;
    size_t number_count;
    pattern *exceptions;
    size_t exception_count;

    size_t largest_pattern;
    bool names_ignore_case;
    bool number_then_keyword;
    bool name_escapes;
    bool joins_lines;
    bool has_regex;
    bool follows_brackets; /* regular expressions or code in strings need this */
};

static inline char lower(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
}

static inline bool has_class(const tok_rules *rules, char c, unsigned classes)
{
    return (rules->classes[(unsigned char)c] & classes) != 0;
}

/* Longest literal at text[at], or NULL. m is needed for exceptions only. */
const literal *literal_find(const tok_rules *rules, const literal_table *table, const char *text,
                            size_t size, size_t at, machine *m);
const word *word_find(const tok_rules *rules, const char *text, size_t length);

/* ---- list.c ---- */

typedef struct item {
    char *text;
    size_t length;
    size_t offset, line, column;
    unsigned char type;    /* tok_type */
    unsigned char problem; /* tok_problem */
    bool is_space;
    bool has_position;
    bool owns_text; /* text is a block of its own, not part of tok_list.pool */
} item;

/* Tokens are kept in an array with a gap at the place of the last edit. */
struct tok_list {
    tok_allocator allocator;
    item *items;
    size_t capacity;
    size_t gap_start, gap_end; /* items[gap_start .. gap_end - 1] are unused */
    char *pool;                /* texts of the tokens that came from the source */
    tok_diagnostic *diagnostics;
    size_t diagnostic_count;
};

static inline item *list_item(const tok_list *list, size_t index)
{
    return &list->items[index < list->gap_start ? index
                                                : index + (list->gap_end - list->gap_start)];
}

static inline size_t list_count(const tok_list *list)
{
    return list->capacity - (list->gap_end - list->gap_start);
}

/* ---- position.c ---- */

/* Follows a text from its start and knows the position of the next byte. */
typedef struct position {
    size_t offset, line, column;
    bool after_cr; /* the last byte was a CR, which may belong to a CR LF */
} position;

void position_start(position *p);
/* The position of a token that starts here with the byte c. */
void position_mark(position *p, char c, item *token);
void position_advance(position *p, const char *text, size_t length);

/* ---- text.c ---- */

const char *problem_text(tok_problem problem);

/* ---- languages/ ---- */

extern const tok_language language_c, language_cpp, language_python, language_javascript;

#endif
