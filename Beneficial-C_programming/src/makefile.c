#include "makefile.h"

#include <string.h>

bool read_make_rule(const struct buffer *text, struct list *files)
{
    const char *next = text->data ? strchr(text->data, ':') : NULL;
    while (next && !strchr(" \n\\", next[1]))
        next = strchr(next + 1, ':');
    if (!next)
        return false;
    next++;
    size_t length = strlen(next);
    if (length && next[length - 1] == '\n')
        length--;
    const char *end = next + length;
    struct buffer name = {0};
    while (next < end) {
        char character = *next++;
        if (character == '\\' && next < end) {
            if (*next == '\n') {
                next++;
                character = ' ';
            } else if (*next == ' ' || *next == '\t' || *next == '#' || *next == ':' || *next == '\\') {
                /* A backslash in front of another character stands for itself; two of them only before a blank. */
                const char *run = next;
                while (run < end && *run == '\\')
                    run++;
                bool special = run < end && (*run == ' ' || *run == '\t' || *run == '#' || *run == ':');
                if (special || *next != '\\') {
                    buffer_add(&name, next++, 1);
                    continue;
                }
            }
        } else if (character == '$' && next < end && *next == '$') {
            next++;
            buffer_add(&name, "$", 1);
            continue;
        }
        if (character == ' ' || character == '\t') {
            if (name.size)
                list_add(files, name.data);
            name = (struct buffer){0};
        } else {
            /* A line end that is not at the end of the text can only be a part of a name. */
            buffer_add(&name, &character, 1);
        }
    }
    if (name.size)
        list_add(files, name.data);
    return true;
}

bool read_linker_rule(const struct buffer *text, struct list *files)
{
    const char *line = text->data ? strchr(text->data, '\n') : NULL;
    if (!line)
        return false;
    while (*++line == ' ') {
        size_t length = strcspn(line, "\n");
        const char *next = line + length;
        const char *name = line + strspn(line, " ");
        length -= (size_t)(name - line);
        if (length >= 2 && memcmp(name + length - 2, " \\", 2) == 0)
            length -= 2;
        if (length)
            list_add(files, keep_bytes(name, length));
        if (!*next)
            break;
        line = next;
    }
    return files->count > 0;
}

bool read_arrow_lines(const struct buffer *text, struct list *files)
{
    struct set seen = {0};
    for (const char *line = text->data; line && *line;) {
        size_t length = strcspn(line, "\n");
        if (starts_with(line, "-> ")) {
            const char *start = line + 3 + strspn(line + 3, " ");
            char *name = keep_bytes(start, length - (size_t)(start - line));
            if (set_add(&seen, name))
                list_add(files, name);
        }
        line += length + (line[length] != '\0');
    }
    return files->count > 0;
}
