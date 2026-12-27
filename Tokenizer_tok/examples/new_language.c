/* Rules for a language that the library does not know: a subset of SQL. */
#include <tok/tok.h>

#include <stdio.h>

static const tok_comment_rule comments[] = {
    { .open = "--" },                                /* to the end of the line */
    { .open = "/*", .close = "*/", .nested = true },
};

static const tok_string_rule strings[] = {
    /* 'it''s' is one string; a backslash means nothing. */
    { .open = "'", .close = "'", .multiline = true, .doubled = true },
};

static const tok_pattern_rule patterns[] = {
    { TOK_VARIABLE, "\"([^\"]|\"\")+\"" }, /* "a name in quotes" */
    { TOK_VARIABLE, ":[a-z_]\\w*" },       /* :parameter */
};

static const tok_number_rule numbers[] = {
    { "(\\d+(\\.\\d*)?|\\.\\d+)(e[+\\-]?\\d+)?", NULL },
};

static const char *const operators[] = { "=", "<>", "<", ">", "<=", ">=", "+",
                                         "-", "*",  "/", "||", "." };
static const char *const separators[] = { "(", ")", ",", ";" };
static const char *const types[] = { "integer", "text", "date" };
static const char *const keywords[] = { "select", "from", "where", "and", "or", "not", "as" };

static const tok_language sql = {
    .name = "sql",
    .comments = comments,
    .comment_count = TOK_COUNT(comments),
    .strings = strings,
    .string_count = TOK_COUNT(strings),
    .patterns = patterns,
    .pattern_count = TOK_COUNT(patterns),
    .numbers = numbers,
    .number_count = TOK_COUNT(numbers),
    .operators = TOK_WORDS(operators),
    .separators = TOK_WORDS(separators),
    .types = TOK_WORDS(types),
    .keywords = TOK_WORDS(keywords),
    .names_ignore_case = true,
    .patterns_ignore_case = true,
};

int main(void)
{
    static const char source[] = "SELECT upper(\"full name\"), 'it''s' -- all\n"
                                 "From t WHERE id>=:min AND x<1E3;";
    tok_rules *rules = NULL;
    tok_list *list = NULL;
    tok_rule_error error;
    tok_status status = tok_rules_new(&sql, NULL, &rules, &error);

    if (status == TOK_ERR_RULES) {
        char text[128];

        tok_rule_error_text(&error, text, sizeof text);
        fprintf(stderr, "%s\n", text);
    }
    if (status == TOK_OK)
        status = tok_tokenize(rules, source, TOK_ZERO_TERMINATED, NULL, &list);
    if (status == TOK_OK)
        status = tok_dump(list, 0, tok_count(list), stdout);
    if (status != TOK_OK)
        fprintf(stderr, "%s\n", tok_status_text(status));
    tok_list_free(&list);
    tok_rules_free(&rules);
    return status == TOK_OK ? 0 : 1;
}
