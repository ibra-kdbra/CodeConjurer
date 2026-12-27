/* Language tables: checking them, and features that no ready-made language
 * uses. */
#include "check.h"

#include <pthread.h>

/* ---- Mistakes ---- */

static void expect_mistake(const char *what, const tok_language *language, tok_rule_group group,
                           size_t index, tok_rule_reason reason, const char *message)
{
    tok_rule_error error = { TOK_RULES_NONE, 77, 77, false, TOK_RULE_FINE };
    tok_rules *rules = (tok_rules *)&error;
    char text[200], small[5];

    CONTEXT(what);
    CHECK_STATUS(tok_rules_new(language, NULL, &rules, &error), TOK_ERR_RULES);
    CHECK(rules == NULL);
    CHECK_SIZE(error.group, group);
    CHECK_SIZE(error.index, index);
    CHECK_SIZE(error.reason, reason);
    CHECK_SIZE(tok_rule_error_text(&error, text, sizeof text), strlen(text));
    CHECK_TEXT(text, message);
    CHECK_SIZE(tok_rule_error_text(&error, small, sizeof small), strlen(text));
    CHECK_SIZE(strlen(small), 4);
    /* The error is optional. */
    CHECK_STATUS(tok_rules_new(language, NULL, &rules, NULL), TOK_ERR_RULES);
    CONTEXT("");
}

static void test_mistakes(void)
{
    static const char *const empty_second[] = { "+", "" };
    static const char *const null_third[] = { "+", "-", NULL };
    static const char *const spaced[] = { "+", " -" };
    static const char *const not_names[] = { "int", "unsigned int" };
    static const char *const starts_with_digit[] = { "3d" };
    static const char *const prefixes[] = { "r", "" };
    static const char *const names[] = { "a" };
    static const char *const plus[] = { "+", "and" };

#define ONE(field, count_field, ...) .field = &(__VA_ARGS__), .count_field = 1
#define LANGUAGE(...) &(tok_language){ __VA_ARGS__ }
    expect_mistake("operators: empty", LANGUAGE(.operators = TOK_WORDS(empty_second)),
                   TOK_RULES_OPERATORS, 1, TOK_RULE_EMPTY_ENTRY, "operators[1]: empty entry");
    expect_mistake("operators: NULL", LANGUAGE(.operators = TOK_WORDS(null_third)),
                   TOK_RULES_OPERATORS, 2, TOK_RULE_EMPTY_ENTRY, "operators[2]: empty entry");
    expect_mistake("separators: space", LANGUAGE(.separators = TOK_WORDS(spaced)),
                   TOK_RULES_SEPARATORS, 1, TOK_RULE_SPACE_FIRST,
                   "separators[1]: white space at the start can never match");
    expect_mistake("types: two words", LANGUAGE(.types = TOK_WORDS(not_names)), TOK_RULES_TYPES,
                   1, TOK_RULE_NOT_A_NAME, "types[1]: not a whole name");
    expect_mistake("keywords: digit", LANGUAGE(.keywords = TOK_WORDS(starts_with_digit)),
                   TOK_RULES_KEYWORDS, 0, TOK_RULE_NOT_A_NAME, "keywords[0]: not a whole name");
    expect_mistake("keywords: no list", LANGUAGE(.keywords = { NULL, 3 }), TOK_RULES_KEYWORDS, 0,
                   TOK_RULE_MISSING_LIST, "keywords[0]: there is a count but no list");
    expect_mistake("comments: no list", LANGUAGE(.comment_count = 1), TOK_RULES_COMMENTS, 0,
                   TOK_RULE_MISSING_LIST, "comments[0]: there is a count but no list");
    expect_mistake("comments: no mark",
                   LANGUAGE(.comments = (tok_comment_rule[]){ { .open = "//" }, { 0 } },
                            .comment_count = 2),
                   TOK_RULES_COMMENTS, 1, TOK_RULE_EMPTY_ENTRY, "comments[1]: empty entry");
    expect_mistake("comments: empty close",
                   LANGUAGE(ONE(comments, comment_count, (tok_comment_rule){ "/*", .close = "" })),
                   TOK_RULES_COMMENTS, 0, TOK_RULE_EMPTY_ENTRY, "comments[0]: empty entry");
    expect_mistake("directives: no list", LANGUAGE(.directive_count = 1), TOK_RULES_DIRECTIVES, 0,
                   TOK_RULE_MISSING_LIST, "directives[0]: there is a count but no list");
    expect_mistake("directives: no mark",
                   LANGUAGE(ONE(directives, directive_count, (tok_directive_rule){ 0 })),
                   TOK_RULES_DIRECTIVES, 0, TOK_RULE_EMPTY_ENTRY, "directives[0]: empty entry");
    expect_mistake("directives: path words",
                   LANGUAGE(ONE(directives, directive_count,
                                (tok_directive_rule){ "#", .path_words = TOK_WORDS(empty_second) })),
                   TOK_RULES_DIRECTIVES, 0, TOK_RULE_EMPTY_ENTRY, "directives[0]: empty entry");
    expect_mistake("strings: no list", LANGUAGE(.string_count = 1), TOK_RULES_STRINGS, 0,
                   TOK_RULE_MISSING_LIST, "strings[0]: there is a count but no list");
    expect_mistake("strings: no opening",
                   LANGUAGE(ONE(strings, string_count, (tok_string_rule){ .close = "'" })),
                   TOK_RULES_STRINGS, 0, TOK_RULE_EMPTY_ENTRY, "strings[0]: empty entry");
    expect_mistake("strings: no close",
                   LANGUAGE(ONE(strings, string_count, (tok_string_rule){ .open = "'" })),
                   TOK_RULES_STRINGS, 0, TOK_RULE_NO_CLOSE, "strings[0]: string without closing mark");
    expect_mistake("strings: empty prefix",
                   LANGUAGE(ONE(strings, string_count,
                                (tok_string_rule){ "'", "'", .prefixes = TOK_WORDS(prefixes) })),
                   TOK_RULES_STRINGS, 0, TOK_RULE_EMPTY_ENTRY, "strings[0]: empty entry");
    expect_mistake("strings: no prefix",
                   LANGUAGE(ONE(strings, string_count,
                                (tok_string_rule){ "'", "'", .prefix_required = true })),
                   TOK_RULES_STRINGS, 0, TOK_RULE_NO_PREFIX,
                   "strings[0]: a prefix is required but none is listed");
    expect_mistake("strings: code",
                   LANGUAGE(ONE(strings, string_count,
                                (tok_string_rule){ "'", "'", .code_open = "${" })),
                   TOK_RULES_STRINGS, 0, TOK_RULE_BAD_CODE_OPEN,
                   "strings[0]: the opening of code must end with {, and { and } must be "
                   "separators");
    expect_mistake("patterns: no list", LANGUAGE(.pattern_count = 1), TOK_RULES_PATTERNS, 0,
                   TOK_RULE_MISSING_LIST, "patterns[0]: there is a count but no list");
    expect_mistake("patterns: type",
                   LANGUAGE(ONE(patterns, pattern_count, (tok_pattern_rule){ (tok_type)10, "a" })),
                   TOK_RULES_PATTERNS, 0, TOK_RULE_BAD_TYPE, "patterns[0]: unknown token type");
    expect_mistake("patterns: empty",
                   LANGUAGE(.patterns = (tok_pattern_rule[]){ { TOK_NUMBER, "a" },
                                                              { TOK_NUMBER, "" } },
                            .pattern_count = 2),
                   TOK_RULES_PATTERNS, 1, TOK_RULE_EMPTY_ENTRY, "patterns[1]: empty entry");
    expect_mistake("numbers: no list", LANGUAGE(.number_count = 1), TOK_RULES_NUMBERS, 0,
                   TOK_RULE_MISSING_LIST, "numbers[0]: there is a count but no list");
    expect_mistake("numbers: class",
                   LANGUAGE(.numbers = (tok_number_rule[]){ { "\\d", NULL }, { "1234[a", NULL } },
                            .number_count = 2),
                   TOK_RULES_NUMBERS, 1, TOK_RULE_OPEN_CLASS,
                   "numbers[1], position 4: [ without ]");
    expect_mistake("numbers: valid",
                   LANGUAGE(ONE(numbers, number_count, (tok_number_rule){ "\\d+", "\\d{2" })),
                   TOK_RULES_NUMBERS, 0, TOK_RULE_BAD_COUNT,
                   "numbers[0], position 2: bad repeat count");
    expect_mistake("exceptions: no list", LANGUAGE(.exception_count = 1), TOK_RULES_EXCEPTIONS, 0,
                   TOK_RULE_MISSING_LIST, "exceptions[0]: there is a count but no list");
    expect_mistake("exceptions: not listed",
                   LANGUAGE(ONE(exceptions, exception_count, (tok_exception_rule){ "-", "a" }),
                            .operators = TOK_WORDS(plus)),
                   TOK_RULES_EXCEPTIONS, 0, TOK_RULE_NOT_LISTED,
                   "exceptions[0]: the text is no listed operator or separator");
    expect_mistake("exceptions: a name",
                   LANGUAGE(ONE(exceptions, exception_count, (tok_exception_rule){ "and", "a" }),
                            .operators = TOK_WORDS(plus)),
                   TOK_RULES_EXCEPTIONS, 0, TOK_RULE_NOT_LISTED,
                   "exceptions[0]: the text is no listed operator or separator");
    expect_mistake("exceptions: pattern",
                   LANGUAGE(ONE(exceptions, exception_count, (tok_exception_rule){ "+", "(a" }),
                            .operators = TOK_WORDS(plus)),
                   TOK_RULES_EXCEPTIONS, 0, TOK_RULE_OPEN_GROUP,
                   "exceptions[0], position 0: ( without )");
    expect_mistake("regex: words",
                   LANGUAGE(.regex = { .enabled = true, .value_words = TOK_WORDS(names),
                                       .block_words = TOK_WORDS(empty_second) }),
                   TOK_RULES_REGEX, 1, TOK_RULE_EMPTY_ENTRY, "regex[1]: empty entry");
}

static void test_arguments(void)
{
    tok_language nothing = { 0 };
    tok_rules *rules = NULL;
    int i;

    CHECK_STATUS(tok_rules_new(NULL, NULL, &rules, NULL), TOK_ERR_ARGUMENT);
    CHECK_STATUS(tok_rules_new(&nothing, NULL, NULL, NULL), TOK_ERR_ARGUMENT);
    tok_rules_free(&rules);
    tok_rules_free(NULL);

    /* A table without any rule still splits names and white space. */
    rules = rules_of(&nothing);
    check_tokens(rules, "int a1(\n1+", "V:int _ V:a1 V!:( _ V!:1+");
    tok_rules_free(&rules);
    CHECK(rules == NULL);
    tok_rules_free(&rules);

    for (i = -1; i <= 20; i++) {
        tok_rule_error error = { (tok_rule_group)i, 1, 2, true, (tok_rule_reason)i };
        char text[200];

        CHECK(tok_rule_error_text(&error, text, sizeof text) > 10);
        CHECK(strlen(tok_status_text((tok_status)i)) > 0);
    }
    CHECK(tok_rule_error_text(NULL, NULL, 0) > 0);
    CHECK_TEXT(tok_type_name(TOK_VARIABLE), "variable");
    CHECK(tok_type_name(-1) == NULL && tok_type_name(TOK_TYPE_COUNT) == NULL);
    CHECK_TEXT(tok_version(), TOK_VERSION);
}

/* ---- Features ---- */

/* Nested comments, doubled quotes, words as marks and operators, no case. */
static void test_loose_language(void)
{
    static const char *const operators[] = { "+", ":=", "mod", "<>" };
    static const char *const separators[] = { "(", ")", ";", "begin", "end" };
    static const char *const types[] = { "integer" };
    static const char *const keywords[] = { "If", "then" };
    static const tok_comment_rule comments[] = {
        { .open = "{", .close = "}", .nested = true },
        { .open = "(*", .close = "*)", .nested = true },
        { .open = "rem" },
    };
    static const tok_string_rule strings[] = { { "'", "'", .doubled = true } };
    static const tok_number_rule numbers[] = { { "\\$[0-9a-f]+", NULL }, { "[0-9]+", NULL } };
    static const tok_language language = {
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
        .names_ignore_case = true,
        .patterns_ignore_case = true,
    };
    static const char *const rows[][2] = {
        { "{a{b}c}d", "C:{a{b}c} V:d" },
        { "{a{b}c", "C!:{a{b}c" },
        { "(*(*{*)*)a", "C:(*(*{*)*) V:a" },
        { "'it''s' ''", "S:'it''s' _ S:''" },
        { "'a'''", "S:'a'''" },
        { "'a''", "S!:'a''" },
        { "IF a THEN", "K:IF _ V:a _ K:THEN" },
        { "Integer INTEGER integers", "T:Integer _ T:INTEGER _ V:integers" },
        { "a MOD b modulo", "V:a _ O:MOD _ V:b _ V:modulo" },
        { "Begin End;", "X:Begin _ X:End X:;" },
        { "REM x\nremark", "C:REM~x _ V:remark" },
        { "$FF $fg", "N:$FF _ N!:$fg" },
        { "a:=b<>1", "V:a O::= V:b O:<> N:1" },
        { "f{c}(1)", "F:f C:{c} X:( N:1 X:)" },
    };
    tok_rules *rules = rules_of(&language);
    size_t i;

    for (i = 0; i < TOK_COUNT(rows); i++)
        check_tokens(rules, rows[i][0], rows[i][1]);
    tok_rules_free(&rules);
}

/* Directives without continuation and comments, several marks, "nested" off,
 * templates and regular expressions in a language of the caller. */
static void test_strict_language(void)
{
    static const char *const operators[] = { "+", "++", "=", "/", "." };
    static const char *const separators[] = { "(", ")", "{", "}" };
    static const char *const keywords[] = { "when", "nil", "fast", "slow" };
    static const char *const values[] = { "nil" };
    static const char *const control[] = { "when" };
    static const tok_comment_rule comments[] = { { .open = "--" }, { .open = "--[[", .close = "]]" } };
    static const tok_directive_rule directives[] = { { .mark = "%" }, { .mark = "%%" } };
    static const tok_string_rule strings[] = {
        { "\"", "\"", .escape = '^', .code_open = "#{" },
        { "<<", ">>", .multiline = true },
    };
    static const tok_pattern_rule patterns[] = { { TOK_VARIABLE, "`[^`]+`" },
                                                 { TOK_TYPE, "@[a-z]+" },
                                                 { TOK_KEYWORD, "@[a-z]" } };
    static const tok_exception_rule exceptions[] = { { "++", "[a-z]" } };
    static const tok_language language = {
        .comments = comments,
        .comment_count = TOK_COUNT(comments),
        .directives = directives,
        .directive_count = TOK_COUNT(directives),
        .strings = strings,
        .string_count = TOK_COUNT(strings),
        .patterns = patterns,
        .pattern_count = TOK_COUNT(patterns),
        .exceptions = exceptions,
        .exception_count = TOK_COUNT(exceptions),
        .operators = TOK_WORDS(operators),
        .separators = TOK_WORDS(separators),
        .keywords = TOK_WORDS(keywords),
        .name_extra = "-?",
        .regex = { .enabled = true,
                   .value_words = TOK_WORDS(values),
                   .control_words = TOK_WORDS(control) },
    };
    static const char *const rows[][2] = {
        { "%a -- b\\\nc", "P:%a~--~b\\ _ V:c" },
        { "%% x\n %y", "P:%%~x _ P:%y" },
        { "--[[\n]]%a", "C:--[[|]] V!:% V:a" }, /* a comment in front is not blank here */
        { "--[[ --[[ ]] ]]", "C:--[[~--[[~]] _ V!:]]" },
        /* "-" belongs to names here, so "--" must stand alone. */
        { "-- a\n--b", "C:--~a _ V:--b" },
        { "\"a^\"#{b}c\"", "S:\"a^\"#{ V:b S:}c\"" },
        { "\"a\n", "S!:\"a _" },
        { "<<a\n>>b", "S:<<a|>> V:b" },
        { "`a b`(x) @ab @a", "V:`a~b` X:( V:x X:) _ T:@ab _ T:@a" },
        { "a++ a++b ++", "V:a O:++ _ V:a O:+ O:+ V:b _ O:++" },
        { "empty?(a-b)", "F:empty? X:( V:a-b X:)" },
        { "when (a) /b/ nil / 2", "K:when _ X:( V:a X:) _ S:/b/ _ K:nil _ O:/ _ V!:2" },
    };
    tok_rules *rules = rules_of(&language);
    size_t i;

    for (i = 0; i < TOK_COUNT(rows); i++)
        check_tokens(rules, rows[i][0], rows[i][1]);
    tok_rules_free(&rules);
}

/* The longest match wins, whatever the order; of equal ones the first. */
static void test_longest(void)
{
    static const tok_number_rule numbers[] = {
        { "[0-9]+x[0-9]+", NULL }, { "[0-9]+", "[1-9].*" }, { "[0-9]+", NULL }
    };
    static const tok_pattern_rule patterns[] = {
        { TOK_TYPE, "<[a-z]>?" }, { TOK_KEYWORD, "<[a-z]" }, { TOK_COMMENT, "<[a-z]" }
    };
    static const tok_language language = { .numbers = numbers,
                                           .number_count = TOK_COUNT(numbers),
                                           .patterns = patterns,
                                           .pattern_count = TOK_COUNT(patterns) };
    tok_rules *rules = rules_of(&language);

    check_tokens(rules, "10x20 12 012", "N:10x20 _ N:12 _ N!:012");
    check_tokens(rules, "<a> <b <c+", "T:<a> _ T:<b _ T:<c V!:+");
    tok_rules_free(&rules);
}

/* A comment that exists only at the start does not hide a shorter one. */
static void test_first_line_comment(void)
{
    static const char *const operators[] = { "!", "#" };
    static const tok_comment_rule comments[] = { { .open = "#!", .at_start_only = true },
                                                 { .open = "#", .close = "." } };
    static const tok_language both = { .comments = comments,
                                       .comment_count = 2,
                                       .operators = TOK_WORDS(operators) };
    static const tok_language only = { .comments = comments,
                                       .comment_count = 1,
                                       .operators = TOK_WORDS(operators) };
    tok_rules *rules = rules_of(&both);

    check_tokens(rules, "#!a.b", "C:#!a.b");
    check_tokens(rules, "\xEF\xBB\xBF#!a.b", "X:\xEF\xBB\xBF C:#!a.b");
    check_tokens(rules, "\n#!a.b", "_ C:#!a. V:b");
    check_tokens(rules, "abc#!a.b", "V:abc C:#!a. V:b");
    tok_rules_free(&rules);
    rules = rules_of(&only);
    check_tokens(rules, "abc#!a", "V:abc O:# O:! V:a");
    check_tokens(rules, "\n\n\n#!a", "_ O:# O:! V:a");
    tok_rules_free(&rules);
}

/* The table may be gone after preparing. */
static void test_independence(void)
{
    char open[] = "/*", close[] = "*/", quote[] = "\"", word[] = "word", pattern[] = "[0-9]+";
    const char *words[] = { word };
    tok_comment_rule comment = { .open = open, .close = close };
    tok_string_rule string = { quote, quote, .escape = '\\' };
    tok_number_rule number = { pattern, pattern };
    tok_language language = { .comments = &comment, .comment_count = 1,
                              .strings = &string, .string_count = 1,
                              .numbers = &number, .number_count = 1,
                              .keywords = TOK_WORDS(words) };
    tok_rules *rules = rules_of(&language);

    memset(open, 'x', 2);
    memset(close, 'x', 2);
    quote[0] = 'x';
    memset(word, 'x', 4);
    memset(pattern, 'x', 6);
    words[0] = NULL;
    memset(&comment, 0, sizeof comment);
    memset(&string, 0, sizeof string);
    memset(&number, 0, sizeof number);
    memset(&language, 0, sizeof language);
    check_tokens(rules, "/*a*/word\"b\"12", "C:/*a*/ K:word S:\"b\" N:12");
    tok_rules_free(&rules);
}

/* ---- Threads ---- */

static const char shared_source[] = "`a ${f(/x/g, 1_000)} b`; x = {a: 1.5} / 2; // c\n";

static void *use_rules(void *argument)
{
    const tok_rules *rules = argument;
    size_t *sum = check_memory(calloc(1, sizeof *sum));
    int round;

    for (round = 0; round < 300; round++) {
        tok_list *list = NULL;
        size_t at = 0;
        bool same = false;

        if (tok_tokenize(rules, shared_source, sizeof shared_source - 1, NULL, &list) != TOK_OK)
            continue;
        if (tok_append(list, TOK_NUMBER, "7", 1) == TOK_OK &&
            tok_find(list, 0, TOK_NUMBER, "7", 1, &at) == TOK_OK &&
            tok_list_check(list, rules, &same, NULL) == TOK_OK && same)
            *sum += at;
        tok_list_free(&list);
    }
    return sum;
}

static void test_threads(void)
{
    enum { THREADS = 4 };
    tok_rules *rules = rules_of(tok_language_by_name("javascript"));
    pthread_t threads[THREADS];
    size_t first = 0;
    int i;

    for (i = 0; i < THREADS; i++)
        CHECK(pthread_create(&threads[i], NULL, use_rules, rules) == 0);
    for (i = 0; i < THREADS; i++) {
        void *result = NULL;

        CHECK(pthread_join(threads[i], &result) == 0);
        if (i == 0)
            first = *(size_t *)result;
        CHECK(first > 0);
        CHECK_SIZE(*(size_t *)result, first);
        free(result);
    }
    tok_rules_free(&rules);
}

int main(void)
{
    test_mistakes();
    test_arguments();
    test_loose_language();
    test_strict_language();
    test_first_line_comment();
    test_longest();
    test_independence();
    test_threads();
    return check_result();
}
