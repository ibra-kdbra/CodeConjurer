/*
 * tok - split source code into typed tokens, look at them, change them and
 * write them back.
 *
 * A language is described by a table (tok_language). The table is checked and
 * prepared once (tok_rules); after that any text can be tokenized into a list
 * (tok_list). Joining the texts of all tokens always gives the source again.
 *
 * The library never prints, never ends the process and keeps no global state.
 * Prepared rules can be shared by threads. A list may be read by several
 * threads as long as none changes it.
 */
#ifndef TOK_TOK_H
#define TOK_TOK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>

#if defined(__GNUC__)
#define TOK_API __attribute__((visibility("default")))
#else
#define TOK_API
#endif

#define TOK_VERSION "1.0.0"

#ifdef __cplusplus
extern "C" {
#endif

/* The version of the library that is linked, for example "1.0.0". */
TOK_API const char *tok_version(void);

/* ---- Results -------------------------------------------------------------- */

/* A call that fails changes nothing, neither the list nor output parameters.
 * Functions that create something set it to NULL on failure. */
typedef enum tok_status {
    TOK_OK = 0,
    TOK_NOT_FOUND = 1,    /* a search ended without a result */
    TOK_ERR_ARGUMENT = 2, /* a required pointer is NULL */
    TOK_ERR_MEMORY = 3,   /* out of memory, or a size that cannot be represented */
    TOK_ERR_RULES = 4,    /* the language table has a mistake, see tok_rule_error */
    TOK_ERR_INDEX = 5,    /* index or range outside the list */
    TOK_ERR_TYPE = 6,     /* not one of the ten token types */
    TOK_ERR_EMPTY = 7,    /* a token must have at least one byte */
    TOK_ERR_BUFFER = 8,   /* the buffer is too small */
    TOK_ERR_OUTPUT = 9    /* writing to the stream failed */
} tok_status;

/* One-line English text for a status. Never NULL. */
TOK_API const char *tok_status_text(tok_status status);

/* As a length: the text ends at its first zero byte. */
#define TOK_ZERO_TERMINATED ((size_t)-1)

/*
 * Allocation function supplied by the caller. It behaves like realloc():
 * block == NULL asks for a new block, size == 0 releases the block (the result
 * is ignored), and NULL means that no memory is available. New blocks must be
 * aligned like those of malloc().
 */
typedef struct tok_allocator {
    void *(*resize)(void *context, void *block, size_t size);
    void *context;
} tok_allocator;

/* ---- Tokens ---------------------------------------------------------------- */

typedef enum tok_type {
    TOK_COMMENT = 0,
    TOK_PREPROCESSOR = 1,
    TOK_OPERATOR = 2,
    TOK_NUMBER = 3,
    TOK_STRING = 4,    /* string, character, regular expression, part of a template */
    TOK_SEPARATOR = 5, /* brackets and other punctuation, white space, joined lines */
    TOK_TYPE = 6,      /* a listed type name */
    TOK_KEYWORD = 7,   /* a listed keyword */
    TOK_FUNCTION = 8,  /* another name, followed by "(" */
    TOK_VARIABLE = 9   /* any other name; also bytes that fit no rule */
} tok_type;
#define TOK_TYPE_COUNT 10

/* In searches: any type. */
#define TOK_ANY (-1)

/* "comment", "preprocessor", ... NULL if type is not one of the ten. */
TOK_API const char *tok_type_name(int type);

typedef struct tok_token {
    tok_type type;
    const char *text; /* zero-terminated, but may contain other zero bytes */
    size_t length;
    bool is_space;  /* a separator of white space only */
    bool malformed; /* see tok_diagnostic */

    /* Where the first byte is in the source. Inserted and replaced tokens have
     * no position (all 0) until tok_list_renumber(). */
    bool has_position;
    size_t offset; /* from 0 */
    size_t line;   /* from 1; LF, CR LF and a single CR end a line */
    size_t column; /* from 1, in bytes */
} tok_token;

/* ---- Language tables ------------------------------------------------------- */

/* A list of texts. {0} is the empty list. */
typedef struct tok_words {
    const char *const *items;
    size_t count;
} tok_words;

/* For static arrays: static const char *const names[] = {...};
 *                    .keywords = TOK_WORDS(names) */
#define TOK_COUNT(array) (sizeof(array) / sizeof((array)[0]))
#define TOK_WORDS(array) { (array), TOK_COUNT(array) }

typedef struct tok_comment_rule {
    const char *open;
    const char *close;  /* NULL: the comment ends before the line break */
    bool nested;        /* open and close marks inside are counted */
    bool continues;     /* close == NULL: a backslash before the line break goes on */
    bool at_start_only; /* counts only as the very first text of the source */
} tok_comment_rule;

/* A directive reaches from a mark that is the first text of a line to its end. */
typedef struct tok_directive_rule {
    const char *mark;
    bool continues;       /* a backslash before the line break goes on */
    bool has_comments;    /* comments in it are tokens of their own, except in strings;
                           * a comment before the mark counts as white space */
    tok_words path_words; /* a <...> behind these words cannot contain comments */
} tok_directive_rule;

typedef struct tok_string_rule {
    const char *open;
    const char *close;
    tok_words prefixes;       /* may stand directly before open */
    bool prefix_required;     /* one of them must */
    bool prefix_ignores_case;
    char escape;              /* the character after it is ordinary; 0: none */
    bool multiline;           /* line breaks may occur inside */
    bool continues;           /* not multiline: escape before a line break goes on */
    bool doubled;             /* a doubled closing mark stands for itself */
    bool tagged;              /* open TAG ( ... ) TAG close, as raw strings in C++; line
                               * breaks may occur; escape, multiline, continues,
                               * doubled and code_open have no meaning */
    bool suffix;              /* a name directly behind it is part of it */
    const char *code_open;    /* such as "${": code up to the matching "}" follows,
                               * then the string goes on. Must end with "{", and "{"
                               * and "}" must be separators. */
} tok_string_rule;

typedef struct tok_number_rule {
    const char *pattern; /* what is taken as a number */
    const char *valid;   /* the whole number must match this too, or it is reported as
                          * malformed. NULL: always valid */
} tok_number_rule;

/* Anything else that a pattern can describe. The type is final: a variable does
 * not become a function because of a "(" behind it. */
typedef struct tok_pattern_rule {
    tok_type type;
    const char *pattern;
} tok_pattern_rule;

/* An operator or separator that does not count if a pattern matches behind it. */
typedef struct tok_exception_rule {
    const char *text;
    const char *before;
} tok_exception_rule;

/* Regular expression literals /.../flags. Whether "/" starts one is decided
 * from the tokens before it; see README.md. */
typedef struct tok_regex_rule {
    bool enabled;
    tok_words value_words;   /* keywords that are values: after them "/" divides */
    tok_words control_words; /* after WORD (...) a literal may follow */
    tok_words block_words;   /* a "{" behind them opens a block, not an object */
} tok_regex_rule;

/*
 * All rules of a language. Unused groups stay 0 and mean "none".
 *
 * At each position these are tried in this order: white space, comments,
 * directives, joined lines, strings, patterns, numbers, names, regular
 * expressions, and operators and separators together. Within a group the
 * longest one wins.
 *
 * Names start with a letter, "_" or a byte above 0x7F and go on with these and
 * digits. Types, keywords, and operators and separators that look like names
 * ("and") are compared with whole names.
 */
typedef struct tok_language {
    const char *name;
    tok_words aliases;    /* other names for tok_language_by_name() */
    tok_words extensions; /* of files, without the dot */

    const tok_comment_rule *comments;
    size_t comment_count;
    const tok_directive_rule *directives;
    size_t directive_count;
    const tok_string_rule *strings;
    size_t string_count;
    const tok_pattern_rule *patterns;
    size_t pattern_count;
    const tok_number_rule *numbers;
    size_t number_count;
    const tok_exception_rule *exceptions;
    size_t exception_count;

    tok_words operators;
    tok_words separators;
    tok_words types;
    tok_words keywords;

    const char *name_extra;    /* more characters for names, such as "$" */
    const char *name_marks;    /* characters that start a name if one follows, such as "#" */
    bool name_escapes;         /* \u00e9, \U000000e9 and \u{e9} are part of names */
    bool names_ignore_case;    /* also for all marks that contain letters */
    bool patterns_ignore_case;
    bool number_then_keyword;  /* "1if" is a number and a keyword, not a bad number */
    bool joins_lines;          /* a backslash before a line break is a separator of its own
                                * and does not begin a new line for directives */
    tok_regex_rule regex;
} tok_language;

/* The ready-made languages: "c", "cpp", "python" and "javascript". The by_
 * functions return NULL if there is none. */
TOK_API size_t tok_language_count(void);
TOK_API const tok_language *tok_language_at(size_t index);
TOK_API const tok_language *tok_language_by_name(const char *name);
/* From a path, a file name or an extension with its dot. */
TOK_API const tok_language *tok_language_by_file(const char *path);

/* ---- Checking and preparing a table ----------------------------------------- */

typedef enum tok_rule_group {
    TOK_RULES_NONE,
    TOK_RULES_COMMENTS,
    TOK_RULES_DIRECTIVES,
    TOK_RULES_STRINGS,
    TOK_RULES_PATTERNS,
    TOK_RULES_NUMBERS,
    TOK_RULES_EXCEPTIONS,
    TOK_RULES_OPERATORS,
    TOK_RULES_SEPARATORS,
    TOK_RULES_TYPES,
    TOK_RULES_KEYWORDS,
    TOK_RULES_REGEX
} tok_rule_group;

typedef enum tok_rule_reason {
    TOK_RULE_FINE,
    TOK_RULE_MISSING_LIST,   /* a count without a list */
    TOK_RULE_EMPTY_ENTRY,    /* NULL or "" where a text is needed */
    TOK_RULE_SPACE_FIRST,    /* starts with white space, so it could never match */
    TOK_RULE_NOT_A_NAME,     /* a type or keyword that is not a whole name */
    TOK_RULE_BAD_TYPE,       /* not one of the ten token types */
    TOK_RULE_NO_CLOSE,       /* a string without closing mark */
    TOK_RULE_NO_PREFIX,      /* a prefix is required, but none is listed */
    TOK_RULE_BAD_CODE_OPEN,  /* code_open breaks its conditions */
    TOK_RULE_NOT_LISTED,     /* an exception for no listed operator or separator */
    TOK_RULE_OPEN_CLASS,     /* patterns: [ without ] */
    TOK_RULE_BAD_RANGE,      /* [z-a] */
    TOK_RULE_OPEN_GROUP,     /* ( without ) */
    TOK_RULE_CLOSED_GROUP,   /* ) without ( */
    TOK_RULE_NO_OPERAND,     /* ?, *, + or { with nothing to repeat */
    TOK_RULE_BAD_COUNT,      /* {x}, {3,1} or a count above 1000 */
    TOK_RULE_BAD_ESCAPE,     /* unknown \x, or \ at the end */
    TOK_RULE_MATCHES_EMPTY,  /* the pattern matches the empty text */
    TOK_RULE_TOO_LARGE       /* the pattern is too large or nested too deeply */
} tok_rule_reason;

/* Where the mistake in a table is. */
typedef struct tok_rule_error {
    tok_rule_group group;
    size_t index;    /* of the entry in its group */
    size_t position; /* patterns: of the offending character, from 0 */
    bool in_pattern; /* position has a meaning */
    tok_rule_reason reason;
} tok_rule_error;

/* Writes something like "numbers[0], position 5: [ without ]", always zero-
 * terminated if capacity is not 0. Returns the full length, like snprintf(). */
TOK_API size_t tok_rule_error_text(const tok_rule_error *error, char *buffer, size_t capacity);

typedef struct tok_rules tok_rules;

/* Checks a table and prepares it. The table is not needed afterwards.
 * allocator (NULL: realloc() and free()) and error may be NULL. */
TOK_API tok_status tok_rules_new(const tok_language *language, const tok_allocator *allocator,
                                 tok_rules **rules, tok_rule_error *error);

/* Releases the rules and sets *rules to NULL, so that doing it twice is safe. */
TOK_API void tok_rules_free(tok_rules **rules);

/* ---- Tokenizing -------------------------------------------------------------- */

typedef struct tok_list tok_list;

/*
 * Tokenizes any text, well-formed or not. text may be NULL if length is 0. The
 * list does not refer to text or rules. TOK_ZERO_TERMINATED is allowed as
 * length; with an explicit length, NUL is an ordinary byte.
 */
TOK_API tok_status tok_tokenize(const tok_rules *rules, const char *text, size_t length,
                                const tok_allocator *allocator, tok_list **list);

/* An empty list, to be filled by hand. */
TOK_API tok_status tok_list_new(const tok_allocator *allocator, tok_list **list);

/* Releases a list and sets *list to NULL, so that doing it twice is safe. */
TOK_API void tok_list_free(tok_list **list);

typedef enum tok_problem {
    TOK_PROBLEM_NONE = 0,
    TOK_UNTERMINATED_STRING = 1,
    TOK_UNTERMINATED_COMMENT = 2,
    TOK_UNTERMINATED_RAW_STRING = 3,
    TOK_UNTERMINATED_TEMPLATE = 4,
    TOK_UNTERMINATED_REGEX = 5,
    TOK_UNKNOWN_CHARACTER = 6,
    TOK_MALFORMED_NUMBER = 7
} tok_problem;

typedef struct tok_diagnostic {
    tok_problem problem;
    size_t offset, line, column; /* of the malformed token */
    const char *message;         /* constant text */
} tok_diagnostic;

/* What was malformed in the source, in its order. Edits do not change this. */
TOK_API size_t tok_diagnostic_count(const tok_list *list);
TOK_API tok_status tok_diagnostic_at(const tok_list *list, size_t index,
                                     tok_diagnostic *diagnostic);

/* ---- Reading and changing a list ---------------------------------------------- */

/* Number of tokens; 0 for NULL. */
TOK_API size_t tok_count(const tok_list *list);

/* token->text stays valid until that token is replaced or deleted or the list
 * is released. */
TOK_API tok_status tok_get(const tok_list *list, size_t index, tok_token *token);

/*
 * Text is copied; it may come from the list itself. TOK_ZERO_TERMINATED is
 * allowed as length. Appending and replacing do not depend on the length of the
 * list. Inserting and deleting cost as much as the distance from the last place
 * where that was done, so a pass through a list with many edits is linear.
 */

/* Inserts before index; index == tok_count() means the end. */
TOK_API tok_status tok_insert(tok_list *list, size_t index, tok_type type, const char *text,
                              size_t length);
TOK_API tok_status tok_append(tok_list *list, tok_type type, const char *text, size_t length);
TOK_API tok_status tok_replace(tok_list *list, size_t index, tok_type type, const char *text,
                               size_t length);
TOK_API tok_status tok_delete(tok_list *list, size_t index, size_t count);

/* Gives all tokens the positions they have in the text the list stands for. */
TOK_API tok_status tok_list_renumber(tok_list *list);

/* ---- Writing back --------------------------------------------------------------- */

/* Bytes needed for the text including a final zero byte: 1 for an empty list. */
TOK_API tok_status tok_write_size(const tok_list *list, size_t *size);

/* Writes the text and a final zero byte. needed (may be NULL) is set to the
 * result of tok_write_size() also if capacity is too small (TOK_ERR_BUFFER);
 * the buffer is not touched then. */
TOK_API tok_status tok_write_buffer(const tok_list *list, char *buffer, size_t capacity,
                                    size_t *needed);

/* The text in new memory, zero-terminated. Release it with tok_free(). length
 * (may be NULL) does not count the zero byte. */
TOK_API tok_status tok_write_string(const tok_list *list, char **text, size_t *length);

/* Releases the result of tok_write_string(). NULL is allowed. */
TOK_API void tok_free(void *memory);

/*
 * Would the written text give the same types and texts again? *same is set to
 * the answer and, if it is false, *index to the first token that differs or is
 * missing on one side. index may be NULL.
 */
TOK_API tok_status tok_list_check(const tok_list *list, const tok_rules *rules, bool *same,
                                  size_t *index);

/* ---- Searching -------------------------------------------------------------------- */

/*
 * What to look for: a type or TOK_ANY, and a text or NULL. length belongs to
 * text; TOK_ZERO_TERMINATED is allowed.
 *
 * Results are indexes. Without a result the functions return TOK_NOT_FOUND and
 * leave the output alone. A start equal to tok_count() is allowed.
 */

/* First token from index start on, start included. With neither type nor text
 * that is start itself. */
TOK_API tok_status tok_find(const tok_list *list, size_t start, int type, const char *text,
                            size_t length, size_t *index);

/*
 * The same, skipping what is inside brackets opened after start. The brackets
 * themselves are not inside: both can be found, also if start is one of them.
 * The search ends without a result when the bracket pair around start is closed
 * or when brackets do not fit together. Brackets are the separators
 * ( ) [ ] { }. This and tok_find_partner() need memory for deeply nested
 * brackets and take it from the allocator of the list.
 */
TOK_API tok_status tok_find_level(const tok_list *list, size_t start, int type, const char *text,
                                  size_t length, size_t *index);

/* Partner of the bracket at index. TOK_NOT_FOUND if it has none or if the
 * token is not a bracket. */
TOK_API tok_status tok_find_partner(const tok_list *list, size_t index, size_t *partner);

/* One element of a sequence; text NULL: any text. */
typedef struct tok_element {
    int type; /* or TOK_ANY */
    const char *text;
} tok_element;

enum {
    TOK_SKIP_SPACE = 1,   /* white space in the list is ignored */
    TOK_SKIP_COMMENTS = 2 /* so are comments */
};

/* Do the tokens from start on match the sequence? If so, *end (may be NULL) is
 * the index behind the last one. */
TOK_API tok_status tok_match(const tok_list *list, size_t start, const tok_element *sequence,
                             size_t count, unsigned flags, size_t *end);

/* Prints count tokens from start on to a stream, one per line: index, position,
 * type and text with control characters escaped. */
TOK_API tok_status tok_dump(const tok_list *list, size_t start, size_t count, FILE *stream);

#ifdef __cplusplus
}
#endif

#endif
