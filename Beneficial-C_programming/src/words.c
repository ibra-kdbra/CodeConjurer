#include "words.h"

#include <glob.h>
#include <string.h>

void words_add(struct words *words, const char *text, const char *pattern)
{
    if (words->count == words->room) {
        size_t room = words->room ? words->room * 2 : 16;
        struct word *larger = keep(room * sizeof *larger);
        if (words->count)
            memcpy(larger, words->item, words->count * sizeof *larger);
        words->item = larger;
        words->room = room;
    }
    words->item[words->count++] = (struct word){text, pattern};
}

/* One word under construction, as plain text and as a pattern in which quoted characters have a backslash. */
struct draft {
    struct buffer text;
    struct buffer pattern;
    bool open;      /* something was seen, if only a pair of quotes */
    bool wild;      /* an unquoted * or ? */
    bool bracket;   /* an unquoted [ */
    bool set;       /* ... and a later unquoted ] */
};

static void draft_add(struct draft *draft, char character, bool quoted)
{
    draft->open = true;
    buffer_add(&draft->text, &character, 1);
    if (quoted && strchr("*?[]\\", character))
        buffer_add(&draft->pattern, "\\", 1);
    buffer_add(&draft->pattern, &character, 1);
    if (quoted)
        return;
    if (character == '*' || character == '?')
        draft->wild = true;
    else if (character == '[')
        draft->bracket = true;
    else if (character == ']' && draft->bracket)
        draft->set = true;
}

static void draft_finish(struct draft *draft, struct words *into)
{
    if (!draft->open)
        return;
    const char *text = draft->text.data ? draft->text.data : "";
    words_add(into, text, draft->wild || draft->set ? draft->pattern.data : NULL);
    *draft = (struct draft){0};
}

const char *split_words(const char *text, bool lines, struct words *into)
{
    struct draft draft = {0};
    char quote = 0;
    for (const char *next = text; *next; next++) {
        char character = *next;
        if (quote == '\'') {
            if (character == '\'')
                quote = 0;
            else
                draft_add(&draft, character, true);
        } else if (quote == '"') {
            if (character == '"')
                quote = 0;
            else if (character == '\\' && next[1] && strchr("\"\\$`", next[1]))
                draft_add(&draft, *++next, true);
            else
                draft_add(&draft, character, true);
        } else if (character == '\'' || character == '"') {
            quote = character;
            draft.open = true;
        } else if (character == '\\') {
            /* At the very end there is nothing to protect: the backslash stands for itself. */
            if (next[1])
                next++;
            draft_add(&draft, *next, true);
        } else if (character == ' ' || character == '\t' || (lines && strchr("\n\r\f\v", character))) {
            draft_finish(&draft, into);
        } else {
            draft_add(&draft, character, false);
        }
    }
    if (quote)
        return "unclosed quote";
    draft_finish(&draft, into);
    return NULL;
}

void matching_files(const char *directory, const char *pattern, struct list *into)
{
    struct buffer full = {0};
    for (const char *next = directory; *next; next++) {
        if (strchr("*?[]\\", *next))
            buffer_add(&full, "\\", 1);
        buffer_add(&full, next, 1);
    }
    buffer_text(&full, pattern);

    glob_t found = {0};
    if (glob(full.data, 0, NULL, &found) == 0)
        for (size_t i = 0; i < found.gl_pathc; i++)
            list_add(into, keep_text(found.gl_pathv[i]));
    globfree(&found);
}

char *shell_quoted(const char *text)
{
    static const char plain[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789%+,-./:=@_";
    if (*text && !text[strspn(text, plain)])
        return keep_text(text);
    struct buffer quoted = {0};
    buffer_text(&quoted, "'");
    for (; *text; text++) {
        if (*text == '\'')
            buffer_text(&quoted, "'\\''");
        else
            buffer_add(&quoted, text, 1);
    }
    buffer_text(&quoted, "'");
    return quoted.data;
}
