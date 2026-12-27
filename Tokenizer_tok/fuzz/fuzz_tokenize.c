/*
 * libFuzzer target. The first byte chooses a ready-made language, or a table
 * whose only pattern is the text up to the first zero byte. The rest is source
 * text: its tokens must cover it without gaps, and tokenizing them again must
 * give the same list.
 */
#include "tok/tok.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

static void require(int condition)
{
    if (!condition)
        abort();
}

static void check_tokens(const tok_rules *rules, const char *text, size_t size)
{
    size_t offset = 0, line = 1, column = 1, malformed = 0, index, i, j;
    tok_list *list;
    char *back;
    bool same;

    require(tok_tokenize(rules, text, size, NULL, &list) == TOK_OK);
    for (i = 0; i < tok_count(list); i++) {
        tok_token t;

        require(tok_get(list, i, &t) == TOK_OK);
        require(t.has_position && t.offset == offset && t.line == line && t.column == column);
        require(t.length != 0 && t.length <= size - offset);
        require(memcmp(t.text, text + offset, t.length) == 0 && t.text[t.length] == '\0');
        malformed += t.malformed;
        for (j = 0; j < t.length; j++, offset++) {
            column++;
            if (text[offset] == '\n' ||
                (text[offset] == '\r' && (offset + 1 == size || text[offset + 1] != '\n'))) {
                line++;
                column = 1;
            }
        }
        if (i % 16 == 0) { /* each search may read the whole list */
            (void)tok_find_partner(list, i, &index);
            (void)tok_find_level(list, i, TOK_SEPARATOR, ",", 1, &index);
        }
    }
    require(offset == size);
    require(malformed == tok_diagnostic_count(list));
    require(tok_list_check(list, rules, &same, NULL) == TOK_OK && same);
    require(tok_write_string(list, &back, &offset) == TOK_OK);
    require(offset == size && (size == 0 || memcmp(back, text, size) == 0));
    tok_free(back);
    tok_list_free(&list);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    static tok_rules *ready[8];
    size_t languages = tok_language_count(), choice;
    const char *text = (const char *)data + 1;

    require(languages < sizeof ready / sizeof ready[0]);
    if (size == 0)
        return 0;
    size--;
    choice = data[0] % (languages + 1);
    if (choice < languages) {
        if (ready[choice] == NULL)
            require(tok_rules_new(tok_language_at(choice), NULL, &ready[choice], NULL) == TOK_OK);
        check_tokens(ready[choice], text, size);
    } else {
        const char *end = memchr(text, '\0', size);

        if (end != NULL) {
            tok_pattern_rule pattern = { TOK_NUMBER, text };
            tok_language language = { .patterns = &pattern,
                                      .pattern_count = 1,
                                      .patterns_ignore_case = data[0] >= 128 };
            tok_rules *rules;

            if (tok_rules_new(&language, NULL, &rules, NULL) == TOK_OK)
                check_tokens(rules, end + 1, size - (size_t)(end + 1 - text));
            tok_rules_free(&rules);
        }
    }
    return 0;
}
