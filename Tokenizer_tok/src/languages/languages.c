/* The list of ready-made languages and how to find one. */
#include "../internal.h"

#include <string.h>

static const tok_language *const all[] = { &language_c, &language_cpp, &language_python,
                                           &language_javascript };

size_t tok_language_count(void)
{
    return TOK_COUNT(all);
}

const tok_language *tok_language_at(size_t index)
{
    return index < TOK_COUNT(all) ? all[index] : NULL;
}

static bool same_text(const char *a, const char *b, bool ignore_case)
{
    if (!ignore_case)
        return strcmp(a, b) == 0;
    while (*a != '\0' && lower(*a) == lower(*b)) {
        a++;
        b++;
    }
    return lower(*a) == lower(*b);
}

static bool is_among(const tok_words *words, const char *text, bool ignore_case)
{
    size_t i;

    for (i = 0; i < words->count; i++) {
        if (same_text(words->items[i], text, ignore_case))
            return true;
    }
    return false;
}

const tok_language *tok_language_by_name(const char *name)
{
    size_t i;

    for (i = 0; name != NULL && i < TOK_COUNT(all); i++) {
        if (same_text(all[i]->name, name, true) || is_among(&all[i]->aliases, name, true))
            return all[i];
    }
    return NULL;
}

const tok_language *tok_language_by_file(const char *path)
{
    const char *dot = path == NULL ? NULL : strrchr(path, '.');
    int ignore_case;
    size_t i;

    if (dot == NULL || strpbrk(dot, "/\\") != NULL)
        return NULL;
    /* "x.C" is C++ and "x.c" is C, but "X.PY" can only be one thing. */
    for (ignore_case = 0; ignore_case <= 1; ignore_case++) {
        for (i = 0; i < TOK_COUNT(all); i++) {
            if (is_among(&all[i]->extensions, dot + 1, ignore_case != 0))
                return all[i];
        }
    }
    return NULL;
}
