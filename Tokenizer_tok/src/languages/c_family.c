/* C (C99 to C23) and C++ (to C++23). */
#include "../internal.h"

/* ---- Common to both ---- */

static const tok_comment_rule comments[] = {
    { .open = "//", .continues = true },
    { .open = "/*", .close = "*/" },
};

static const char *const path_words[] = { "include",       "include_next", "import",
                                          "embed",         "__has_include", "__has_include_next",
                                          "__has_embed" };

static const tok_directive_rule directives[] = {
    { .mark = "#", .continues = true, .has_comments = true, .path_words = TOK_WORDS(path_words) },
};

static const char *const separators[] = { "(", ")", "[", "]", "{", "}", ",", ";" };

/* The preprocessing number of the standards: whatever looks like a number is
 * taken as a whole, and "valid" tells if it is one. */
#define PP_NUMBER "\\.?[0-9]([eEpP][+\\-]|'[0-9A-Za-z_]|[0-9A-Za-z_.\\x80-\\xff])*"

#define DIGITS "[0-9]('?[0-9])*"
#define HEX_DIGITS "[0-9a-fA-F]('?[0-9a-fA-F])*"
#define EXPONENT "([eE][+\\-]?" DIGITS ")"
#define INTEGER                                                                              \
    "(0[xX]" HEX_DIGITS "|0[bB][01]('?[01])*|0('?[0-7])*|[1-9]('?[0-9])*)"
#define FLOATING                                                                             \
    "((" DIGITS ")?\\." DIGITS EXPONENT "?|" DIGITS "\\." EXPONENT "?|" DIGITS EXPONENT       \
    "|0[xX]((" HEX_DIGITS ")?\\." HEX_DIGITS "|" HEX_DIGITS "\\.?)[pP][+\\-]?" DIGITS ")"

/* ---- C ---- */

static const char *const c_quote_prefixes[] = { "L", "u", "U", "u8" };

static const tok_string_rule c_strings[] = {
    { .open = "\"", .close = "\"", .escape = '\\', .continues = true,
      .prefixes = TOK_WORDS(c_quote_prefixes) },
    { .open = "'", .close = "'", .escape = '\\', .continues = true,
      .prefixes = TOK_WORDS(c_quote_prefixes) },
};

static const tok_number_rule c_numbers[] = {
    { PP_NUMBER,
      INTEGER "([uU](l|L|ll|LL|wb|WB)?|(l|L|ll|LL|wb|WB)[uU]?)?|"
      FLOATING "(f|F|l|L|df|DF|dd|DD|dl|DL|[fF](16|32|64|128)x?|[dD](32|64|128)x?)?" },
};

static const char *const c_operators[] = {
    "+",  "-",  "*",  "/",  "%",  "++",  "--",  "==", "!=", "<",  ">", "<=", ">=",
    "&&", "||", "!",  "&",  "|",  "^",   "~",   "<<", ">>", "=",  "+=", "-=", "*=",
    "/=", "%=", "&=", "|=", "^=", "<<=", ">>=", "->", ".",  "...", "?", ":",  "::",
};

static const char *const c_types[] = {
    "void", "char", "short", "int", "long", "float", "double", "signed", "unsigned", "bool",
    "_Bool", "_Complex", "_Imaginary", "_BitInt", "_Decimal32", "_Decimal64", "_Decimal128",
    "size_t", "ssize_t", "ptrdiff_t", "max_align_t", "nullptr_t", "wchar_t", "wint_t", "char8_t",
    "char16_t", "char32_t", "va_list", "time_t", "clock_t", "sig_atomic_t",
    "int8_t", "int16_t", "int32_t", "int64_t", "uint8_t", "uint16_t", "uint32_t", "uint64_t",
    "int_least8_t", "int_least16_t", "int_least32_t", "int_least64_t",
    "uint_least8_t", "uint_least16_t", "uint_least32_t", "uint_least64_t",
    "int_fast8_t", "int_fast16_t", "int_fast32_t", "int_fast64_t",
    "uint_fast8_t", "uint_fast16_t", "uint_fast32_t", "uint_fast64_t",
    "intmax_t", "uintmax_t", "intptr_t", "uintptr_t",
};

static const char *const c_keywords[] = {
    "alignas", "alignof", "auto", "break", "case", "const", "constexpr", "continue", "default",
    "do", "else", "enum", "extern", "false", "for", "goto", "if", "inline", "nullptr", "register",
    "restrict", "return", "sizeof", "static", "static_assert", "struct", "switch", "thread_local",
    "true", "typedef", "typeof", "typeof_unqual", "union", "volatile", "while", "_Alignas",
    "_Alignof", "_Atomic", "_Generic", "_Noreturn", "_Static_assert", "_Thread_local",
};

static const char *const c_extensions[] = { "c", "h" };

const tok_language language_c = {
    .name = "c",
    .extensions = TOK_WORDS(c_extensions),
    .comments = comments,
    .comment_count = TOK_COUNT(comments),
    .directives = directives,
    .directive_count = TOK_COUNT(directives),
    .strings = c_strings,
    .string_count = TOK_COUNT(c_strings),
    .numbers = c_numbers,
    .number_count = TOK_COUNT(c_numbers),
    .operators = TOK_WORDS(c_operators),
    .separators = TOK_WORDS(separators),
    .types = TOK_WORDS(c_types),
    .keywords = TOK_WORDS(c_keywords),
    .name_escapes = true,
    .joins_lines = true,
};

/* ---- C++ ---- */

static const char *const raw_prefixes[] = { "R", "LR", "uR", "UR", "u8R" };

static const tok_string_rule cpp_strings[] = {
    { .open = "\"", .close = "\"", .escape = '\\', .continues = true, .suffix = true,
      .prefixes = TOK_WORDS(c_quote_prefixes) },
    { .open = "'", .close = "'", .escape = '\\', .continues = true, .suffix = true,
      .prefixes = TOK_WORDS(c_quote_prefixes) },
    { .open = "\"", .close = "\"", .tagged = true, .suffix = true,
      .prefixes = TOK_WORDS(raw_prefixes), .prefix_required = true },
};

/* A user-defined suffix starts with "_"; those without are in the standard
 * library: chrono, complex and string_view literals. */
#define CPP_SUFFIX "_[0-9A-Za-z_\\x80-\\xff]*|h|min|s|ms|us|ns|y|d|i|il|if"

static const tok_number_rule cpp_numbers[] = {
    { PP_NUMBER,
      INTEGER "([uU](l|L|ll|LL|z|Z)?|(l|L|ll|LL|z|Z)[uU]?|" CPP_SUFFIX ")?|"
      FLOATING "(f|F|l|L|[fF](16|32|64|128)|bf16|BF16|" CPP_SUFFIX ")?" },
};

static const char *const cpp_operators[] = {
    "+",  "-",  "*",  "/",  "%",  "++",  "--",  "==", "!=", "<",   ">",  "<=", ">=",  "<=>",
    "&&", "||", "!",  "&",  "|",  "^",   "~",   "<<", ">>", "=",   "+=", "-=", "*=",  "/=",
    "%=", "&=", "|=", "^=", "<<=", ">>=", "->", ".",  "...", "?",  ":",  "::", ".*",  "->*",
};

static const char *const cpp_types[] = {
    "void", "char", "short", "int", "long", "float", "double", "signed", "unsigned", "bool",
    "size_t", "ssize_t", "ptrdiff_t", "max_align_t", "nullptr_t", "wchar_t", "wint_t", "char8_t",
    "char16_t", "char32_t", "va_list", "time_t", "clock_t", "sig_atomic_t",
    "int8_t", "int16_t", "int32_t", "int64_t", "uint8_t", "uint16_t", "uint32_t", "uint64_t",
    "int_least8_t", "int_least16_t", "int_least32_t", "int_least64_t",
    "uint_least8_t", "uint_least16_t", "uint_least32_t", "uint_least64_t",
    "int_fast8_t", "int_fast16_t", "int_fast32_t", "int_fast64_t",
    "uint_fast8_t", "uint_fast16_t", "uint_fast32_t", "uint_fast64_t",
    "intmax_t", "uintmax_t", "intptr_t", "uintptr_t",
};

static const char *const cpp_keywords[] = {
    "alignas", "alignof", "and", "and_eq", "asm", "auto", "bitand", "bitor", "break", "case",
    "catch", "class", "co_await", "co_return", "co_yield", "compl", "concept", "const",
    "const_cast", "consteval", "constexpr", "constinit", "continue", "decltype", "default",
    "delete", "do", "dynamic_cast", "else", "enum", "explicit", "export", "extern", "false",
    "for", "friend", "goto", "if", "inline", "mutable", "namespace", "new", "noexcept", "not",
    "not_eq", "nullptr", "operator", "or", "or_eq", "private", "protected", "public", "register",
    "reinterpret_cast", "requires", "return", "sizeof", "static", "static_assert", "static_cast",
    "struct", "switch", "template", "this", "thread_local", "throw", "true", "try", "typedef",
    "typeid", "typename", "union", "using", "virtual", "volatile", "while", "xor", "xor_eq",
};

static const char *const cpp_aliases[] = { "c++", "cxx" };
static const char *const cpp_extensions[] = { "cpp", "cc", "cxx", "c++", "C", "hpp", "hh", "hxx",
                                              "h++", "H", "ipp", "tpp", "inl" };

const tok_language language_cpp = {
    .name = "cpp",
    .aliases = TOK_WORDS(cpp_aliases),
    .extensions = TOK_WORDS(cpp_extensions),
    .comments = comments,
    .comment_count = TOK_COUNT(comments),
    .directives = directives,
    .directive_count = TOK_COUNT(directives),
    .strings = cpp_strings,
    .string_count = TOK_COUNT(cpp_strings),
    .numbers = cpp_numbers,
    .number_count = TOK_COUNT(cpp_numbers),
    .operators = TOK_WORDS(cpp_operators),
    .separators = TOK_WORDS(separators),
    .types = TOK_WORDS(cpp_types),
    .keywords = TOK_WORDS(cpp_keywords),
    .name_escapes = true,
    .joins_lines = true,
};
