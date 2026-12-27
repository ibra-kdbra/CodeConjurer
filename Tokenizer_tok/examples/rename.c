/* Renames a variable or function in C source, leaving strings and comments alone. */
#include <tok/tok.h>

#include <stdio.h>
#include <string.h>

int main(void)
{
    static const char source[] = "int sum(int n) /* sum of 1..n */\n"
                                 "{\n"
                                 "    return n < 1 ? 0 : n + sum(n - 1); // \"sum\"\n"
                                 "}\n";
    tok_rules *rules = NULL;
    tok_list *list = NULL;
    tok_token token;
    tok_status status;
    char *text = NULL;
    size_t i = 0, calls = 0;
    bool same = false;

    status = tok_rules_new(tok_language_by_name("c"), NULL, &rules, NULL);
    if (status == TOK_OK)
        status = tok_tokenize(rules, source, strlen(source), NULL, &list);

    /* The first tokens, one per line. */
    if (status == TOK_OK)
        status = tok_dump(list, 0, 9, stdout);

    while (status == TOK_OK &&
           tok_find(list, i, TOK_FUNCTION, "sum", TOK_ZERO_TERMINATED, &i) == TOK_OK) {
        status = tok_replace(list, i, TOK_FUNCTION, "total", TOK_ZERO_TERMINATED);
        calls++;
    }
    if (status == TOK_OK)
        status = tok_list_renumber(list);
    /* Where is the last one now? */
    if (status == TOK_OK && tok_get(list, 0, &token) == TOK_OK) {
        for (i = 0; tok_find(list, i, TOK_FUNCTION, "total", 5, &i) == TOK_OK; i++)
            tok_get(list, i, &token);
        printf("%zu replaced, the last one is in line %zu, column %zu\n", calls, token.line,
               token.column);
    }
    /* Does the text still mean the same tokens? */
    if (status == TOK_OK)
        status = tok_list_check(list, rules, &same, NULL);
    if (status == TOK_OK)
        status = tok_write_string(list, &text, NULL);
    if (status == TOK_OK)
        printf("%s\n%s", same ? "consistent" : "inconsistent", text);
    else
        fprintf(stderr, "%s\n", tok_status_text(status));

    tok_free(text);
    tok_list_free(&list);
    tok_rules_free(&rules);
    return status == TOK_OK ? 0 : 1;
}
