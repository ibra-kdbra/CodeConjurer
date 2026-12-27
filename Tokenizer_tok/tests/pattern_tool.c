/* Answers lines "pattern TAB text" with the number of bytes that the pattern
 * matches at the start of the text, or -1. For python_oracle.py. */
#include "check.h"

int main(void)
{
    char line[1000];

    while (fgets(line, sizeof line, stdin) != NULL) {
        char *text = strchr(line, '\t');
        tok_pattern_rule rule = { TOK_NUMBER, line };
        tok_language language = { .patterns = &rule, .pattern_count = 1 };
        tok_rules *rules;
        tok_list *list;
        tok_token t;

        if (text == NULL)
            return 1;
        *text++ = '\0';
        text[strcspn(text, "\n")] = '\0';
        rules = rules_of(&language);
        list = tokenize_bytes(rules, text, strlen(text));
        printf("%d\n", tok_get(list, 0, &t) == TOK_OK && t.type == TOK_NUMBER ? (int)t.length : -1);
        tok_list_free(&list);
        tok_rules_free(&rules);
    }
    return check_result();
}
