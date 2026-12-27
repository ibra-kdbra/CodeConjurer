/* Python 3.8 to 3.14. */
#include "../internal.h"

static const tok_comment_rule comments[] = { { .open = "#" } };

/* In any case and, for the pairs, in any order. */
static const char *const prefixes[] = { "r", "b", "u", "f", "t", "rb", "br", "rf", "fr", "rt",
                                        "tr" };

/* A backslash protects a quote also in raw strings, so one rule serves all. */
#define QUOTES(mark, lines)                                                                  \
    { .open = (mark), .close = (mark), .escape = '\\', .multiline = (lines),                  \
      .continues = true, .prefixes = TOK_WORDS(prefixes), .prefix_ignores_case = true }

static const tok_string_rule strings[] = {
    QUOTES("\"\"\"", true),
    QUOTES("'''", true),
    QUOTES("\"", false),
    QUOTES("'", false),
};

#define DIGITS "[0-9](_?[0-9])*"
#define EXPONENT "([eE][+\\-]?" DIGITS ")"
#define PREFIXED "0[xX](_?[0-9a-fA-F])+|0[oO](_?[0-7])+|0[bB](_?[01])+"

static const tok_number_rule numbers[] = {
    /* The second pattern refuses what the first one takes too much of: whole
     * numbers with leading zeros. */
    { PREFIXED "|(" DIGITS "(\\.(" DIGITS ")?)?|\\." DIGITS ")" EXPONENT "?[jJ]?",
      PREFIXED "|0(_?0)*|[1-9](_?[0-9])*|(" DIGITS "\\.(" DIGITS ")?|\\." DIGITS ")" EXPONENT
      "?[jJ]?|" DIGITS "(" EXPONENT "[jJ]?|[jJ])" },
};

static const char *const operators[] = {
    "+",  "-",  "*",  "**",  "/",  "//", "%",  "@",  "<<",  ">>",  "&",   "|",   "^",   "~",
    ":=", "<",  ">",  "<=",  ">=", "==", "!=", "->", "=",   "+=",  "-=",  "*=",  "/=",  "//=",
    "%=", "@=", "&=", "|=",  "^=", ">>=", "<<=", "**=", ".", "...",
};

static const char *const separators[] = { "(", ")", "[", "]", "{", "}", ",", ";", ":" };

static const char *const types[] = {
    "bool", "bytearray", "bytes", "complex", "dict", "float", "frozenset", "int", "list",
    "memoryview", "object", "range", "set", "slice", "str", "tuple",
};

static const char *const keywords[] = {
    "False", "None", "True", "and", "as", "assert", "async", "await", "break", "class",
    "continue", "def", "del", "elif", "else", "except", "finally", "for", "from", "global", "if",
    "import", "in", "is", "lambda", "nonlocal", "not", "or", "pass", "raise", "return", "try",
    "while", "with", "yield",
};

static const char *const aliases[] = { "py", "python3" };
static const char *const extensions[] = { "py", "pyi", "pyw" };

const tok_language language_python = {
    .name = "python",
    .aliases = TOK_WORDS(aliases),
    .extensions = TOK_WORDS(extensions),
    .comments = comments,
    .comment_count = TOK_COUNT(comments),
    .strings = strings,
    .string_count = TOK_COUNT(strings),
    .numbers = numbers,
    .number_count = TOK_COUNT(numbers),
    .operators = TOK_WORDS(operators),
    .separators = TOK_WORDS(separators),
    .types = TOK_WORDS(types),
    .keywords = TOK_WORDS(keywords),
    .number_then_keyword = true,
    .joins_lines = true,
};
