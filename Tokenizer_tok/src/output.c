/* From a list back to text. */
#include "internal.h"

#include <string.h>

/* ---- Writing back ---- */

tok_status tok_write_size(const tok_list *list, size_t *size)
{
    size_t sum = 1, i;

    if (list == NULL || size == NULL)
        return TOK_ERR_ARGUMENT;
    for (i = 0; i < list_count(list); i++) {
        if (!size_add(&sum, list_item(list, i)->length))
            return TOK_ERR_MEMORY;
    }
    *size = sum;
    return TOK_OK;
}

static void join(const tok_list *list, char *to)
{
    size_t i;

    for (i = 0; i < list_count(list); i++) {
        const item *token = list_item(list, i);

        memcpy(to, token->text, token->length);
        to += token->length;
    }
    *to = '\0';
}

tok_status tok_write_buffer(const tok_list *list, char *buffer, size_t capacity, size_t *needed)
{
    size_t size;
    tok_status status = tok_write_size(list, &size);

    if (status != TOK_OK)
        return status;
    if (buffer == NULL && capacity != 0)
        return TOK_ERR_ARGUMENT;
    if (needed != NULL)
        *needed = size;
    if (capacity < size)
        return TOK_ERR_BUFFER;
    join(list, buffer);
    return TOK_OK;
}

tok_status tok_write_string(const tok_list *list, char **text, size_t *length)
{
    size_t size;
    tok_status status;
    char *made;

    if (text == NULL)
        return TOK_ERR_ARGUMENT;
    *text = NULL;
    status = tok_write_size(list, &size);
    if (status != TOK_OK)
        return status;
    made = memory_new_copy(&list->allocator, size);
    if (made == NULL)
        return TOK_ERR_MEMORY;
    join(list, made);
    *text = made;
    if (length != NULL)
        *length = size - 1;
    return TOK_OK;
}

/* ---- Checking ---- */

tok_status tok_list_check(const tok_list *list, const tok_rules *rules, bool *same, size_t *index)
{
    tok_list *again = NULL;
    size_t length, common, i;
    char *text;
    tok_status status;

    if (list == NULL || rules == NULL || same == NULL)
        return TOK_ERR_ARGUMENT;
    status = tok_write_string(list, &text, &length);
    if (status != TOK_OK)
        return status;
    status = tok_tokenize(rules, text, length, &list->allocator, &again);
    tok_free(text);
    if (status != TOK_OK)
        return status;

    common = list_count(list) < list_count(again) ? list_count(list) : list_count(again);
    for (i = 0; i < common; i++) {
        const item *mine = list_item(list, i), *theirs = list_item(again, i);

        if (mine->type != theirs->type || mine->length != theirs->length ||
            memcmp(mine->text, theirs->text, mine->length) != 0)
            break;
    }
    *same = i == list_count(list) && i == list_count(again);
    if (!*same && index != NULL)
        *index = i;
    tok_list_free(&again);
    return TOK_OK;
}

/* ---- Printing ---- */

static void dump_text(const char *text, size_t length, FILE *stream)
{
    static const char plain[] = "\\\"\n\r\t", letters[] = "\\\"nrt";
    size_t i;

    for (i = 0; i < length; i++) {
        unsigned char c = (unsigned char)text[i];
        const char *found = c == '\0' ? NULL : strchr(plain, c);

        if (found != NULL) {
            putc('\\', stream);
            putc(letters[found - plain], stream);
        } else if (c < 0x20 || c == 0x7F) {
            fprintf(stream, "\\x%02x", c);
        } else {
            putc(c, stream);
        }
    }
}

tok_status tok_dump(const tok_list *list, size_t start, size_t count, FILE *stream)
{
    size_t i;

    if (list == NULL || stream == NULL)
        return TOK_ERR_ARGUMENT;
    if (start > list_count(list) || count > list_count(list) - start)
        return TOK_ERR_INDEX;
    for (i = start; i < start + count; i++) {
        const item *token = list_item(list, i);

        if (token->has_position)
            fprintf(stream, "%zu %zu:%zu ", i, token->line, token->column);
        else
            fprintf(stream, "%zu - ", i);
        fprintf(stream, "%s%s \"", tok_type_name(token->type),
                token->problem != TOK_PROBLEM_NONE ? "!" : "");
        dump_text(token->text, token->length, stream);
        fputs("\"\n", stream);
    }
    return ferror(stream) ? TOK_ERR_OUTPUT : TOK_OK;
}
