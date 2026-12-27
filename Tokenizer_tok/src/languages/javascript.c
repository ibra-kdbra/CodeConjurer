/* JavaScript (ECMAScript 2024). */
#include "../internal.h"

static const tok_comment_rule comments[] = {
    { .open = "//" },
    { .open = "/*", .close = "*/" },
    { .open = "#!", .at_start_only = true },
};

static const tok_string_rule strings[] = {
    { .open = "\"", .close = "\"", .escape = '\\', .continues = true },
    { .open = "'", .close = "'", .escape = '\\', .continues = true },
    { .open = "`", .close = "`", .escape = '\\', .multiline = true, .code_open = "${" },
};

#define DIGITS "[0-9](_?[0-9])*"

static const tok_number_rule numbers[] = {
    { "0[xX][0-9a-fA-F](_?[0-9a-fA-F])*n?|0[oO][0-7](_?[0-7])*n?|0[bB][01](_?[01])*n?|" DIGITS
      "n|(" DIGITS "(\\.(" DIGITS ")?)?|\\." DIGITS ")([eE][+\\-]?" DIGITS ")?",
      NULL },
};

/* In "a?.5:1" there is a "?" and a number. */
static const tok_exception_rule exceptions[] = { { "?.", "[0-9]" } };

/* "?\?=" is "??=" for compilers that know trigraphs. */
static const char *const operators[] = {
    "+",   "-",   "*",    "/",   "%",   "**",  "++",  "--",  "<<",  ">>",  ">>>", "&",   "|",
    "^",   "~",   "&&",   "||",  "??",  "!",   "=",   "+=",  "-=",  "*=",  "/=",  "%=",  "**=",
    "<<=", ">>=", ">>>=", "&=",  "|=",  "^=",  "&&=", "||=", "?\?=", "==",  "!=",  "===", "!==",
    "<",   ">",   "<=",   ">=",  "=>",  "?",   "?.",  ":",   ".",   "...",
};

static const char *const separators[] = { "(", ")", "[", "]", "{", "}", ",", ";" };

/* Words like "async", "get" and "of" depend on the context and are names. */
static const char *const keywords[] = {
    "await", "break", "case", "catch", "class", "const", "continue", "debugger", "default",
    "delete", "do", "else", "enum", "export", "extends", "false", "finally", "for", "function",
    "if", "import", "in", "instanceof", "let", "new", "null", "return", "static", "super",
    "switch", "this", "throw", "true", "try", "typeof", "var", "void", "while", "with", "yield",
};

static const char *const value_words[] = { "false", "null", "super", "this", "true" };
static const char *const control_words[] = { "for", "if", "while", "with" };
static const char *const block_words[] = { "do", "else", "finally", "try" };

static const char *const aliases[] = { "js", "ecmascript" };
static const char *const extensions[] = { "js", "mjs", "cjs" };

const tok_language language_javascript = {
    .name = "javascript",
    .aliases = TOK_WORDS(aliases),
    .extensions = TOK_WORDS(extensions),
    .comments = comments,
    .comment_count = TOK_COUNT(comments),
    .strings = strings,
    .string_count = TOK_COUNT(strings),
    .numbers = numbers,
    .number_count = TOK_COUNT(numbers),
    .exceptions = exceptions,
    .exception_count = TOK_COUNT(exceptions),
    .operators = TOK_WORDS(operators),
    .separators = TOK_WORDS(separators),
    .keywords = TOK_WORDS(keywords),
    .name_extra = "$",
    .name_marks = "#",
    .name_escapes = true,
    .regex = {
        .enabled = true,
        .value_words = TOK_WORDS(value_words),
        .control_words = TOK_WORDS(control_words),
        .block_words = TOK_WORDS(block_words),
    },
};
