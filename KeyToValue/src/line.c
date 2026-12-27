/* The grammar of one line. */
#include "internal.h"

#include <string.h>

static size_t skip_spaces(const char *s, size_t n, size_t i)
{
    while (i < n && s[i] == ' ')
        i++;
    return i;
}

/* Index of the quote that ends the text opened at "open", or n. */
static size_t closing_quote(const char *s, size_t n, size_t open)
{
    size_t i;

    for (i = open + 1; i < n; i++) {
        if (s[i] == '\\')
            i++;
        else if (s[i] == '"')
            return i;
    }
    return n;
}

static void bad(line_parts *parts, k2v_issue issue, size_t at)
{
    parts->type = LINE_BAD;
    parts->issue = issue;
    parts->issue_at = at;
}

/* Scans the array whose "[" is at "open". Returns the index after its "]", or
 * 0 after reporting a problem. */
static size_t scan_array(const char *s, size_t n, size_t open, line_parts *parts)
{
    size_t i = skip_spaces(s, n, open + 1);
    size_t comma = 0;

    parts->count = 0;
    if (i < n && s[i] == ']')
        return i + 1;

    for (;;) {
        size_t item = i, end;
        bool empty;

        if (i == n) {
            bad(parts, K2V_ISSUE_OPEN_ARRAY, n);
            return 0;
        }
        if (s[i] == ',' || (s[i] == ']' && comma != 0)) {
            /* The comma that has no item after it, or before it. */
            bad(parts, K2V_ISSUE_EXTRA_COMMA, s[i] == ',' ? i : comma);
            return 0;
        }
        if (s[i] == '[') {
            bad(parts, K2V_ISSUE_NESTED_ARRAY, i);
            return 0;
        }
        if (s[i] != '"') {
            bad(parts, K2V_ISSUE_UNQUOTED_ITEM, i);
            return 0;
        }
        end = closing_quote(s, n, i);
        if (end == n) {
            bad(parts, K2V_ISSUE_OPEN_STRING, i);
            return 0;
        }
        empty = end == item + 1;
        i = skip_spaces(s, n, end + 1);

        /* A single empty item stands for the empty array. */
        if (empty && comma == 0 && i < n && s[i] == ']')
            return i + 1;
        if (empty && (comma != 0 || (i < n && s[i] == ','))) {
            bad(parts, K2V_ISSUE_EMPTY_ITEM, item);
            return 0;
        }
        parts->count++;

        if (i == n) {
            bad(parts, K2V_ISSUE_OPEN_ARRAY, n);
            return 0;
        }
        switch (s[i]) {
        case ']':
            return i + 1;
        case ',':
            comma = i;
            i = skip_spaces(s, n, i + 1);
            break;
        case '"':
            bad(parts, K2V_ISSUE_NO_COMMA, i);
            return 0;
        case '[':
            bad(parts, K2V_ISSUE_NESTED_ARRAY, i);
            return 0;
        default:
            bad(parts, K2V_ISSUE_UNQUOTED_ITEM, i);
            return 0;
        }
    }
}

/* Finds the "=" that ends the key and sets the key. False after a problem. */
static bool scan_key(const char *s, size_t n, size_t *equals, line_parts *parts)
{
    size_t start = skip_spaces(s, n, 0);
    size_t quote = n, last_pair = n, i, end;

    for (i = start; i < n && s[i] != '='; i++) {
        if (s[i] == '\\')
            last_pair = i++;
        else if (s[i] == '"' && quote == n)
            quote = i;
    }
    if (i >= n) {
        bad(parts, K2V_ISSUE_NO_EQUALS, start);
        return false;
    }
    if (quote != n) {
        bad(parts, K2V_ISSUE_QUOTE_IN_KEY, quote);
        return false;
    }
    end = i;
    while (end > start && s[end - 1] == ' ')
        end--;
    if (end == start) {
        bad(parts, K2V_ISSUE_EMPTY_KEY, i);
        return false;
    }
    /* A key does not end with a space, and half of a pair is no key either. */
    if (last_pair != n && end == last_pair + 1) {
        bad(parts, K2V_ISSUE_ESCAPED_SPACE, last_pair);
        return false;
    }
    parts->key_start = start;
    parts->key_length = end - start;
    if (s[start] == '\t' || s[end - 1] == '\t') {
        parts->tab_at_edge = true;
        parts->tab_at = s[start] == '\t' ? start : end - 1;
    }
    *equals = i;
    return true;
}

void line_scan(const char *s, size_t n, line_parts *parts)
{
    const char *nul;
    size_t i = 0, after;

    memset(parts, 0, sizeof *parts);

    nul = n == 0 ? NULL : memchr(s, '\0', n);
    if (nul != NULL) {
        bad(parts, K2V_ISSUE_NUL_BYTE, (size_t)(nul - s));
        return;
    }

    while (i < n && (s[i] == ' ' || s[i] == '\t'))
        i++;
    if (i == n || s[i] == '#') {
        parts->type = i == n ? LINE_BLANK : LINE_COMMENT;
        return;
    }

    if (!scan_key(s, n, &i, parts))
        return;
    i = skip_spaces(s, n, i + 1);
    if (i == n) {
        bad(parts, K2V_ISSUE_NO_VALUE, n);
        return;
    }

    parts->value_start = i;
    if (s[i] == '"') {
        size_t end = closing_quote(s, n, i);

        if (end == n) {
            bad(parts, K2V_ISSUE_OPEN_STRING, i);
            return;
        }
        parts->kind = K2V_SCALAR;
        parts->count = 1;
        after = end + 1;
    } else if (s[i] == '[') {
        after = scan_array(s, n, i, parts);
        if (after == 0)
            return;
        parts->kind = K2V_ARRAY;
    } else {
        bad(parts, K2V_ISSUE_UNQUOTED_VALUE, i);
        return;
    }
    parts->value_length = after - i;

    i = skip_spaces(s, n, after);
    if (i < n) {
        bad(parts, K2V_ISSUE_TRAILING_TEXT, i);
        return;
    }
    parts->type = LINE_ENTRY;
}

piece line_next_quoted(const char *s, size_t *at)
{
    piece found;
    size_t i = *at;

    while (s[i] != '"')
        i++;
    found.text = s + i + 1;
    for (i++; s[i] != '"'; i++) {
        if (s[i] == '\\')
            i++;
    }
    found.length = (size_t)(s + i - found.text);
    *at = i + 1;
    return found;
}
