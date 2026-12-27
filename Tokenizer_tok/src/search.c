/* Searching a list. */
#include "internal.h"

#include <string.h>

/* What a search looks for. */
typedef struct target {
    int type;
    const char *text;
    size_t length;
} target;

static bool fits(const item *token, const target *wanted)
{
    if (wanted->type != TOK_ANY && token->type != wanted->type)
        return false;
    return wanted->text == NULL || (token->length == wanted->length &&
                                    memcmp(token->text, wanted->text, wanted->length) == 0);
}

/* Checks the arguments that all searches share. */
static tok_status make_target(const tok_list *list, size_t start, int type, const char *text,
                              size_t length, const size_t *index, target *made)
{
    if (list == NULL || index == NULL)
        return TOK_ERR_ARGUMENT;
    if (type != TOK_ANY && (type < 0 || type >= TOK_TYPE_COUNT))
        return TOK_ERR_TYPE;
    if (start > list_count(list))
        return TOK_ERR_INDEX;
    if (text != NULL && length == TOK_ZERO_TERMINATED)
        length = strlen(text);
    *made = (target){ type, text, length };
    return TOK_OK;
}

tok_status tok_find(const tok_list *list, size_t start, int type, const char *text, size_t length,
                    size_t *index)
{
    target wanted;
    tok_status status = make_target(list, start, type, text, length, index, &wanted);
    size_t i;

    if (status != TOK_OK)
        return status;
    for (i = start; i < list_count(list); i++) {
        if (fits(list_item(list, i), &wanted)) {
            *index = i;
            return TOK_OK;
        }
    }
    return TOK_NOT_FOUND;
}

/* ---- Brackets ---- */

/* The bracket a token is, or 0. */
static char bracket_of(const item *token)
{
    if (token->type != TOK_SEPARATOR || token->length != 1 || token->text[0] == '\0' ||
        strchr("()[]{}", token->text[0]) == NULL)
        return 0;
    return token->text[0];
}

static bool opens(char bracket)
{
    return bracket == '(' || bracket == '[' || bracket == '{';
}

static char partner_of(char bracket)
{
    static const char brackets[] = "()[]{}";
    size_t at = (size_t)(strchr(brackets, bracket) - brackets);

    return brackets[at ^ 1];
}

/* The partners that open brackets are waiting for. */
typedef struct nesting {
    const tok_allocator *allocator;
    char *waiting;
    size_t depth, capacity;
} nesting;

static bool enter(nesting *n, char bracket)
{
    char *grown = memory_grow(n->allocator, n->waiting, n->depth, &n->capacity, 1);

    if (grown == NULL)
        return false;
    n->waiting = grown;
    n->waiting[n->depth++] = partner_of(bracket);
    return true;
}

/* False if this is not the bracket that must come next. */
static bool leave(nesting *n, char bracket)
{
    return n->depth != 0 && n->waiting[--n->depth] == bracket;
}

tok_status tok_find_level(const tok_list *list, size_t start, int type, const char *text,
                          size_t length, size_t *index)
{
    target wanted;
    tok_status status = make_target(list, start, type, text, length, index, &wanted);
    nesting inside = { 0 };
    size_t i;

    if (status != TOK_OK)
        return status;
    inside.allocator = &list->allocator;
    status = TOK_NOT_FOUND;
    for (i = start; i < list_count(list); i++) {
        const item *token = list_item(list, i);
        char bracket = bracket_of(token);

        if (bracket != 0 && !opens(bracket) && !leave(&inside, bracket)) {
            /* At the start it belongs to the level outside its pair; later it
             * closes the pair around the start, or a pair of another kind. */
            if (i != start)
                break;
        }
        if (inside.depth == 0 && fits(token, &wanted)) {
            *index = i;
            status = TOK_OK;
            break;
        }
        if (opens(bracket) && !enter(&inside, bracket)) {
            status = TOK_ERR_MEMORY;
            break;
        }
    }
    memory_release(&list->allocator, inside.waiting);
    return status;
}

tok_status tok_find_partner(const tok_list *list, size_t index, size_t *partner)
{
    nesting inside = { 0 };
    tok_status status = TOK_NOT_FOUND;
    bool forward;
    size_t i;

    if (list == NULL || partner == NULL)
        return TOK_ERR_ARGUMENT;
    if (index >= list_count(list))
        return TOK_ERR_INDEX;
    if (bracket_of(list_item(list, index)) == 0)
        return TOK_NOT_FOUND;

    inside.allocator = &list->allocator;
    forward = opens(bracket_of(list_item(list, index)));
    /* Backwards the last step makes i wrap around to a value above the count. */
    for (i = index; i < list_count(list); i = forward ? i + 1 : i - 1) {
        char bracket = bracket_of(list_item(list, i));

        if (bracket == 0)
            continue;
        if (opens(bracket) == forward) {
            if (!enter(&inside, bracket)) {
                status = TOK_ERR_MEMORY;
                break;
            }
        } else if (!leave(&inside, bracket)) {
            break;
        } else if (inside.depth == 0) {
            *partner = i;
            status = TOK_OK;
            break;
        }
    }
    memory_release(&list->allocator, inside.waiting);
    return status;
}

/* ---- Sequences ---- */

tok_status tok_match(const tok_list *list, size_t start, const tok_element *sequence, size_t count,
                     unsigned flags, size_t *end)
{
    size_t at = start, i;

    if (list == NULL || (sequence == NULL && count != 0))
        return TOK_ERR_ARGUMENT;
    if (start > list_count(list))
        return TOK_ERR_INDEX;
    for (i = 0; i < count; i++) {
        if (sequence[i].type != TOK_ANY &&
            (sequence[i].type < 0 || sequence[i].type >= TOK_TYPE_COUNT))
            return TOK_ERR_TYPE;
    }
    for (i = 0; i < count; i++) {
        target wanted = { sequence[i].type, sequence[i].text, 0 };

        if (wanted.text != NULL)
            wanted.length = strlen(wanted.text);
        for (; at < list_count(list); at++) {
            const item *token = list_item(list, at);

            if (!((flags & TOK_SKIP_SPACE) != 0 && token->is_space) &&
                !((flags & TOK_SKIP_COMMENTS) != 0 && token->type == TOK_COMMENT))
                break;
        }
        if (at == list_count(list) || !fits(list_item(list, at), &wanted))
            return TOK_NOT_FOUND;
        at++;
    }
    if (end != NULL)
        *end = at;
    return TOK_OK;
}
