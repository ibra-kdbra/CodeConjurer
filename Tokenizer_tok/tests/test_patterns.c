/* The notation of patterns: what matches, how far, and what is refused. */
#include "check.h"

/* Prepares a language that has only this pattern, or returns NULL. */
static tok_rules *pattern_rules(const char *pattern, bool ignore_case, tok_rule_error *error)
{
    tok_pattern_rule rule = { TOK_NUMBER, pattern };
    tok_language language = { .patterns = &rule,
                              .pattern_count = 1,
                              .patterns_ignore_case = ignore_case };
    tok_rules *rules = NULL;

    tok_rules_new(&language, NULL, &rules, error);
    return rules;
}

enum { NO_MATCH = -1 };

/* Bytes matched at the start of text. */
static int match_length(const tok_rules *rules, const char *text, size_t length)
{
    tok_list *list = tokenize_bytes(rules, text, length);
    tok_token t;
    int result = NO_MATCH;

    if (tok_get(list, 0, &t) == TOK_OK && t.type == TOK_NUMBER)
        result = (int)t.length;
    tok_list_free(&list);
    return result;
}

typedef struct match_row {
    const char *pattern, *text;
    int length;
} match_row;

static const match_row matches[] = {
    { "[0-9]{2}", "12345", 2 },
    { "[^a]", "a", NO_MATCH },
    { "[0-9][0-9]?", "5", 1 },
    { "[a-z]*x", "abx", 3 },
    { "(ab)+", "abab", 4 },
    { "a|b", "b", 1 },
    { "x$", "x", 1 },
    /* Classes. */
    { "[abc]+", "cabd", 3 },
    { "[a-cx-z]+", "axzd", 3 },
    { "[^a-c]+", "xyzabc", 3 },
    { "[]a]+", "a]b", 2 },
    { "[^]a]+", "xy]", 2 },
    { "[a-]+", "-a-b", 3 },
    { "[-a]+", "-a-b", 3 },
    { "[\\]\\-\\\\]+", "\\]-a", 3 },
    { "[a^]+", "^a^b", 3 },
    { "[.$*]+", "*.$x", 3 },
    { "[\\d_]+", "1_2x", 3 },
    { "[^\\d]+", "ab1", 2 },
    { "[\\x41-\\x43]+", "ABCD", 3 },
    { "[\\x80-\\xff]+", "\xC3\xA9x", 2 },
    /* A dot is any byte but a line break. */
    { "a.c", "abc", 3 },
    { "a.c", "a\nc", NO_MATCH },
    { "a.*", "ab\xFF\ncd", 3 },
    /* Escapes. */
    { "\\d\\w\\s\\D\\W\\S", "1_ x-y", 6 },
    { "a\\.b", "a.b", 3 },
    { "a\\.b", "axb", NO_MATCH },
    { "\\(\\)\\[\\]\\{\\}\\|\\?\\*\\+\\^\\$\\\\", "()[]{}|?*+^$\\", 13 },
    { "a\\nb\\tc\\r\\f\\v", "a\nb\tc\r\f\v", 8 },
    { "\\x61\\x7A", "az", 2 },
    { "\"/'", "\"/'", 3 },
    { "a^b]}", "a^b]}", 5 },
    /* Repeating, as much as possible or, with "?", as little as possible. */
    { "ab?c", "ac", 2 },
    { "ab?c", "abc", 3 },
    { "ab*c", "abbbc", 5 },
    { "ab+c", "ac", NO_MATCH },
    { "a+", "aaab", 3 },
    { "a+?", "aaab", 1 },
    { "a+?b", "aaab", 4 },
    { "ab??", "ab", 1 },
    { "ab??c", "abc", 3 },
    { "ab*?", "abb", 1 },
    { "\"(.*?)\"", "\"a\"b\"", 3 },
    { "\"(.*)\"", "\"a\"b\"", 5 },
    { "a{3}", "aa", NO_MATCH },
    { "a{2,}", "aaaaa", 5 },
    { "a{2,}", "a", NO_MATCH },
    { "a{2,3}", "aaaaa", 3 },
    { "a{2,3}?", "aaaaa", 2 },
    { "a{2,}?", "aaaaa", 2 },
    { "a{2}?", "aaaaa", 2 },
    { "a{0,2}b", "aab", 3 },
    { "a{0,2}b", "b", 1 },
    { "a{0}b", "b", 1 },
    { "a{0,0}b", "ab", NO_MATCH },
    { "(ab){2,3}", "ababababab", 6 },
    { "(ab|c){3}", "abcabc", 5 },
    { "x(a?b?)*y", "xabbay", 6 },
    { "x(a*)*y", "xaay", 4 },
    { "x(a*)+", "xaab", 3 },
    { "((a|b)*c)+", "abcacb", 5 },
    /* The first alternative that leads to a match wins, not the longest. */
    { "a|ab", "ab", 1 },
    { "(a|ab)c", "abc", 3 },
    { "(a|ab)(c|bcd)", "abcd", 4 },
    { "(ab|)x", "x", 1 },
    { "(|ab)x", "abx", 3 },
    { "(a|b|c)d", "cd", 2 },
    { "abc|def|g", "def", 3 },
    /* The end of a line does not take the line break. */
    { "a+$", "aa\nb", 2 },
    { "a+$", "aa\r\nb", 2 },
    { "a+$", "aab", NO_MATCH },
    { "a(b|$)", "a", 1 },
    { "a$\\nb", "a\nb", 3 },
    { "(a$|ab)", "ab", 2 },
    /* Matches begin where they are tried, never later. */
    { "b", "ab", NO_MATCH },
};

static void test_matches(void)
{
    size_t i;

    for (i = 0; i < TOK_COUNT(matches); i++) {
        const match_row *row = &matches[i];
        tok_rule_error error = { TOK_RULES_NONE, 0, 0, false, TOK_RULE_FINE };
        tok_rules *rules = pattern_rules(row->pattern, false, &error);
        int length;

        CONTEXT(row->pattern);
        CHECK(rules != NULL);
        if (rules == NULL)
            continue;
        length = match_length(rules, row->text, strlen(row->text));
        if (length != row->length) {
            CHECK(!"the match has the expected length");
            fprintf(stderr, "    text %s: actual %d, expected %d\n", row->text, length, row->length);
        }
        tok_rules_free(&rules);
    }
    CONTEXT("");
}

static void test_case(void)
{
    tok_rules *exact = pattern_rules("[a-f]x\\x41", false, NULL);
    tok_rules *relaxed = pattern_rules("[a-f]x\\x41", true, NULL);
    tok_rules *inverted = pattern_rules("[^a]", true, NULL);

    CHECK(match_length(exact, "bxA", 3) == 3);
    CHECK(match_length(exact, "BxA", 3) == NO_MATCH);
    CHECK(match_length(exact, "bXA", 3) == NO_MATCH);
    CHECK(match_length(relaxed, "BXa", 3) == 3);
    CHECK(match_length(relaxed, "GXa", 3) == NO_MATCH);
    CHECK(match_length(inverted, "A", 1) == NO_MATCH);
    CHECK(match_length(inverted, "b", 1) == 1);
    tok_rules_free(&exact);
    tok_rules_free(&relaxed);
    tok_rules_free(&inverted);
}

typedef struct mistake_row {
    const char *pattern;
    tok_rule_reason reason;
    size_t position;
} mistake_row;

static const mistake_row mistakes[] = {
    { "[a", TOK_RULE_OPEN_CLASS, 0 },
    { "ab[^", TOK_RULE_OPEN_CLASS, 2 },
    { "[]", TOK_RULE_OPEN_CLASS, 0 },
    { "x[b-a]", TOK_RULE_BAD_RANGE, 2 },
    { "[\\d-z]", TOK_RULE_FINE, 0 },
    { "[a-\\d]", TOK_RULE_BAD_RANGE, 1 },
    { "a(b", TOK_RULE_OPEN_GROUP, 1 },
    { "a((b)", TOK_RULE_OPEN_GROUP, 1 },
    { "ab)c", TOK_RULE_CLOSED_GROUP, 2 },
    { "*a", TOK_RULE_NO_OPERAND, 0 },
    { "a|+", TOK_RULE_NO_OPERAND, 2 },
    { "(?a)", TOK_RULE_NO_OPERAND, 1 },
    { "a**", TOK_RULE_NO_OPERAND, 2 },
    { "a{2}{3}", TOK_RULE_NO_OPERAND, 4 },
    { "$*", TOK_RULE_NO_OPERAND, 1 },
    { "{2}", TOK_RULE_NO_OPERAND, 0 },
    { "a{", TOK_RULE_BAD_COUNT, 1 },
    { "a{}", TOK_RULE_BAD_COUNT, 1 },
    { "a{x}", TOK_RULE_BAD_COUNT, 1 },
    { "a{,3}", TOK_RULE_BAD_COUNT, 1 },
    { "a{3,1}", TOK_RULE_BAD_COUNT, 1 },
    { "a{1001}", TOK_RULE_BAD_COUNT, 1 },
    { "a{99999999999999999999}", TOK_RULE_BAD_COUNT, 1 },
    { "a{1,2,3}", TOK_RULE_BAD_COUNT, 1 },
    { "a\\", TOK_RULE_BAD_ESCAPE, 1 },
    { "a\\q", TOK_RULE_BAD_ESCAPE, 1 },
    { "\\1", TOK_RULE_BAD_ESCAPE, 0 },
    { "\\xg0", TOK_RULE_BAD_ESCAPE, 0 },
    { "\\x4", TOK_RULE_BAD_ESCAPE, 0 },
    { "[\\", TOK_RULE_BAD_ESCAPE, 1 },
    { "a*", TOK_RULE_MATCHES_EMPTY, 0 },
    { "(a?)(b|)", TOK_RULE_MATCHES_EMPTY, 0 },
    { "$", TOK_RULE_MATCHES_EMPTY, 0 },
    { "ab|a|", TOK_RULE_MATCHES_EMPTY, 0 },
    { "a{0}", TOK_RULE_MATCHES_EMPTY, 0 },
    { "a{1000}", TOK_RULE_FINE, 0 },
};

static void test_mistakes(void)
{
    char deep[1000];
    size_t i;

    for (i = 0; i < TOK_COUNT(mistakes); i++) {
        const mistake_row *row = &mistakes[i];
        tok_rule_error error = { TOK_RULES_NONE, 0, 0, false, TOK_RULE_FINE };
        tok_rules *rules = pattern_rules(row->pattern, false, &error);

        CONTEXT(row->pattern);
        CHECK((rules == NULL) == (row->reason != TOK_RULE_FINE));
        CHECK_SIZE(error.reason, row->reason);
        if (row->reason != TOK_RULE_FINE) {
            CHECK_SIZE(error.group, TOK_RULES_PATTERNS);
            CHECK_SIZE(error.index, 0);
            CHECK(error.in_pattern);
            CHECK_SIZE(error.position, row->position);
        }
        tok_rules_free(&rules);
    }
    CONTEXT("");

    /* Too large and too deep patterns are refused, not run into the ground. */
    {
        tok_rule_error error = { TOK_RULES_NONE, 0, 0, false, TOK_RULE_FINE };

        CHECK(pattern_rules("((a{1000}){1000}){1000}", false, &error) == NULL);
        CHECK_SIZE(error.reason, TOK_RULE_TOO_LARGE);
        memset(deep, '(', 500);
        memset(deep + 500, ')', 499);
        deep[999] = '\0';
        CHECK(pattern_rules(deep, false, &error) == NULL);
        CHECK_SIZE(error.reason, TOK_RULE_TOO_LARGE);
    }
}

/* Patterns that take exponential time when alternatives are tried in turn. */
static void test_hard_patterns(void)
{
    static const char *const patterns[] = { "(a*)*b", "(a|a)*b", "(a+)+b", "(a|aa)+b",
                                            "a{0,30}a{30}b" };
    char text[2001];
    size_t i;

    memset(text, 'a', sizeof text - 1);
    text[sizeof text - 1] = '\0';
    for (i = 0; i < TOK_COUNT(patterns); i++) {
        tok_rules *rules = pattern_rules(patterns[i], false, NULL);

        CONTEXT(patterns[i]);
        CHECK(match_length(rules, text, 40) == NO_MATCH);
        text[40] = 'b';
        CHECK(match_length(rules, text, 41) == 41);
        text[40] = 'a';
        tok_rules_free(&rules);
    }
    CONTEXT("");
}

int main(void)
{
    test_matches();
    test_case();
    test_mistakes();
    test_hard_patterns();
    return check_result();
}
