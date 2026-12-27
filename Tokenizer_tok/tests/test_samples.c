/*
 * Compares the tokens of whole files with lists written by hand. The files
 * tests/data/sample.* use every construct of the languages; each line of
 * sample.*.tokens is "LINE:COLUMN TYPE TEXT", with "!" behind the type of a
 * malformed token and \n, \t and \\ in the text. White space is not listed.
 */
#include "samples.h"

static size_t put_escaped(char *out, const tok_token *t)
{
    size_t used = (size_t)sprintf(out, "%zu:%zu %s%s ", t->line, t->column,
                                  tok_type_name(t->type), t->malformed ? "!" : "");
    size_t i;

    for (i = 0; i < t->length; i++) {
        if (t->text[i] == '\n' || t->text[i] == '\t' || t->text[i] == '\\') {
            out[used++] = '\\';
            out[used++] = t->text[i] == '\n' ? 'n' : t->text[i] == '\t' ? 't' : '\\';
        } else {
            out[used++] = t->text[i];
        }
    }
    out[used] = '\0';
    return used;
}

int main(int argc, char **argv)
{
    size_t s;

    if (argc != 2) {
        fprintf(stderr, "usage: %s DATA_FOLDER\n", argv[0]);
        return 2;
    }
    for (s = 0; s < TOK_COUNT(samples); s++) {
        size_t length, expected_length, count = 0, i;
        char *text = read_sample(argv[1], samples[s].file, "", &length);
        char *expected = read_sample(argv[1], samples[s].file, ".tokens", &expected_length);
        char *line = strtok(expected, "\n"), *found = check_memory(malloc(2 * length + 100));
        tok_rules *rules = rules_of(tok_language_by_name(samples[s].language));
        tok_list *list = tokenize_bytes(rules, text, length);
        tok_token t;
        bool same = false;

        CONTEXT(samples[s].file);
        check_invariants(list, text, length);
        for (i = 0; tok_get(list, i, &t) == TOK_OK; i++) {
            if (t.is_space)
                continue;
            put_escaped(found, &t);
            CHECK_TEXT(found, line == NULL ? "nothing" : line);
            if (line == NULL || strcmp(found, line) != 0)
                break; /* all others would differ, too */
            line = strtok(NULL, "\n");
            count++;
        }
        CHECK(line == NULL);
        CHECK(count > 100);
        CHECK_STATUS(tok_list_check(list, rules, &same, NULL), TOK_OK);
        CHECK(same);
        tok_list_free(&list);
        tok_rules_free(&rules);
        free(found);
        free(expected);
        free(text);
    }
    return check_result();
}
