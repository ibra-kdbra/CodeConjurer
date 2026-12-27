/* The list of tokens: creating, reading and changing it. */
#include "internal.h"

#include <string.h>

tok_status tok_list_new(const tok_allocator *allocator, tok_list **out)
{
    tok_allocator a = memory_allocator(allocator);
    tok_list *list;

    if (out == NULL)
        return TOK_ERR_ARGUMENT;
    *out = NULL;
    list = memory_resize(&a, NULL, sizeof *list);
    if (list == NULL)
        return TOK_ERR_MEMORY;
    memset(list, 0, sizeof *list);
    list->allocator = a;
    *out = list;
    return TOK_OK;
}

void tok_list_free(tok_list **list_pointer)
{
    tok_list *list = list_pointer == NULL ? NULL : *list_pointer;
    tok_allocator a;
    size_t count, i;

    if (list == NULL)
        return;
    a = list->allocator;
    count = list_count(list);
    for (i = 0; i < count; i++) {
        item *token = list_item(list, i);

        if (token->owns_text)
            memory_release(&a, token->text);
    }
    memory_release(&a, list->items);
    memory_release(&a, list->pool);
    memory_release(&a, list->diagnostics);
    memory_release(&a, list);
    *list_pointer = NULL;
}

/* ---- Reading ---- */

size_t tok_count(const tok_list *list)
{
    return list == NULL ? 0 : list_count(list);
}

tok_status tok_get(const tok_list *list, size_t index, tok_token *token)
{
    const item *from;

    if (list == NULL || token == NULL)
        return TOK_ERR_ARGUMENT;
    if (index >= list_count(list))
        return TOK_ERR_INDEX;
    from = list_item(list, index);
    *token = (tok_token){
        .type = (tok_type)from->type,
        .text = from->text,
        .length = from->length,
        .is_space = from->is_space,
        .malformed = from->problem != TOK_PROBLEM_NONE,
        .has_position = from->has_position,
        .offset = from->offset,
        .line = from->line,
        .column = from->column,
    };
    return TOK_OK;
}

size_t tok_diagnostic_count(const tok_list *list)
{
    return list == NULL ? 0 : list->diagnostic_count;
}

tok_status tok_diagnostic_at(const tok_list *list, size_t index, tok_diagnostic *diagnostic)
{
    if (list == NULL || diagnostic == NULL)
        return TOK_ERR_ARGUMENT;
    if (index >= list->diagnostic_count)
        return TOK_ERR_INDEX;
    *diagnostic = list->diagnostics[index];
    return TOK_OK;
}

/* ---- Changing ---- */

static bool is_white_space(const char *text, size_t length)
{
    size_t i;

    for (i = 0; i < length; i++) {
        if (text[i] != ' ' && (text[i] < '\t' || text[i] > '\r'))
            return false;
    }
    return true;
}

/* Makes a token with a copy of text, which may belong to the list itself. */
static tok_status make_item(const tok_list *list, tok_type type, const char *text, size_t length,
                            item *made)
{
    if (text == NULL)
        return TOK_ERR_ARGUMENT;
    if ((unsigned)type >= TOK_TYPE_COUNT)
        return TOK_ERR_TYPE;
    if (length == TOK_ZERO_TERMINATED)
        length = strlen(text);
    if (length == 0)
        return TOK_ERR_EMPTY;

    memset(made, 0, sizeof *made);
    made->text = memory_resize(&list->allocator, NULL, length + 1);
    if (made->text == NULL)
        return TOK_ERR_MEMORY;
    memcpy(made->text, text, length);
    made->text[length] = '\0';
    made->length = length;
    made->type = (unsigned char)type;
    made->is_space = type == TOK_SEPARATOR && is_white_space(text, length);
    made->owns_text = true;
    return TOK_OK;
}

static void move_gap(tok_list *list, size_t index)
{
    size_t moved;

    if (index < list->gap_start) {
        moved = list->gap_start - index;
        memmove(list->items + list->gap_end - moved, list->items + index,
                moved * sizeof *list->items);
        list->gap_start -= moved;
        list->gap_end -= moved;
    } else if (index > list->gap_start) {
        moved = index - list->gap_start;
        memmove(list->items + list->gap_start, list->items + list->gap_end,
                moved * sizeof *list->items);
        list->gap_start += moved;
        list->gap_end += moved;
    }
}

/* Makes sure that the gap has room for one more token. */
static bool widen_gap(tok_list *list)
{
    size_t old_capacity = list->capacity, behind = old_capacity - list->gap_end;
    item *grown;

    if (list->gap_start != list->gap_end)
        return true;
    grown = memory_grow(&list->allocator, list->items, old_capacity, &list->capacity,
                        sizeof *grown);
    if (grown == NULL)
        return false;
    list->items = grown;
    memmove(grown + list->capacity - behind, grown + list->gap_end, behind * sizeof *grown);
    list->gap_end = list->capacity - behind;
    return true;
}

tok_status tok_insert(tok_list *list, size_t index, tok_type type, const char *text,
                      size_t length)
{
    tok_status status;
    item made;

    if (list == NULL)
        return TOK_ERR_ARGUMENT;
    if (index > list_count(list))
        return TOK_ERR_INDEX;
    status = make_item(list, type, text, length, &made);
    if (status != TOK_OK)
        return status;
    if (!widen_gap(list)) {
        memory_release(&list->allocator, made.text);
        return TOK_ERR_MEMORY;
    }
    move_gap(list, index);
    list->items[list->gap_start++] = made;
    return TOK_OK;
}

tok_status tok_append(tok_list *list, tok_type type, const char *text, size_t length)
{
    return tok_insert(list, tok_count(list), type, text, length);
}

tok_status tok_replace(tok_list *list, size_t index, tok_type type, const char *text,
                       size_t length)
{
    tok_status status;
    item made, *old;

    if (list == NULL)
        return TOK_ERR_ARGUMENT;
    if (index >= list_count(list))
        return TOK_ERR_INDEX;
    status = make_item(list, type, text, length, &made);
    if (status != TOK_OK)
        return status;
    old = list_item(list, index);
    if (old->owns_text)
        memory_release(&list->allocator, old->text);
    *old = made;
    return TOK_OK;
}

tok_status tok_delete(tok_list *list, size_t index, size_t count)
{
    size_t i;

    if (list == NULL)
        return TOK_ERR_ARGUMENT;
    if (index > list_count(list) || count > list_count(list) - index)
        return TOK_ERR_INDEX;
    for (i = index; i < index + count; i++) {
        item *gone = list_item(list, i);

        if (gone->owns_text)
            memory_release(&list->allocator, gone->text);
    }
    /* Bring the gap to the nearer end of the range, or leave it inside. */
    if (list->gap_start < index)
        move_gap(list, index);
    else if (list->gap_start > index + count)
        move_gap(list, index + count);
    list->gap_end += index + count - list->gap_start;
    list->gap_start = index;
    return TOK_OK;
}

tok_status tok_list_renumber(tok_list *list)
{
    size_t count = tok_count(list), i;
    position p;

    if (list == NULL)
        return TOK_ERR_ARGUMENT;
    position_start(&p);
    for (i = 0; i < count; i++) {
        item *token = list_item(list, i);

        position_mark(&p, token->text[0], token);
        position_advance(&p, token->text, token->length);
    }
    return TOK_OK;
}
