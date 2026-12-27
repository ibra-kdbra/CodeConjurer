/* Text to values and back. */
#define _POSIX_C_SOURCE 200809L
#include "internal.h"

#include <locale.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* The <ctype.h> functions depend on the locale. */
static bool is_digit(char c)
{
    return c >= '0' && c <= '9';
}

static bool is_hex_digit(char c)
{
    return is_digit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

static const char *skip_spaces(const char *s)
{
    return s + strspn(s, " ");
}

/* ---- Integers and booleans ---- */

k2v_status k2v_parse_int64(const char *text, int64_t *value)
{
    const char *s;
    bool negative = false, overflow = false;
    uint64_t limit, sum = 0;

    if (text == NULL || value == NULL)
        return K2V_ERR_ARGUMENT;
    s = skip_spaces(text);
    if (*s == '+' || *s == '-')
        negative = *s++ == '-';
    if (!is_digit(*s))
        return K2V_ERR_NOT_NUMBER;
    limit = (uint64_t)INT64_MAX + negative;
    for (; is_digit(*s); s++) {
        unsigned digit = (unsigned)(*s - '0');

        /* Go on after an overflow: "999...9x" is not a number at all. */
        if (overflow || sum > (limit - digit) / 10)
            overflow = true;
        else
            sum = sum * 10 + digit;
    }
    if (*skip_spaces(s) != '\0')
        return K2V_ERR_NOT_NUMBER;
    if (overflow)
        return K2V_ERR_RANGE;
    *value = negative && sum != 0 ? -(int64_t)(sum - 1) - 1 : (int64_t)sum;
    return K2V_OK;
}

k2v_status k2v_parse_bool(const char *text, bool *value)
{
    bool is_true;

    if (text == NULL || value == NULL)
        return K2V_ERR_ARGUMENT;
    is_true = strcmp(text, "true") == 0;
    if (!is_true && strcmp(text, "false") != 0)
        return K2V_ERR_NOT_BOOL;
    *value = is_true;
    return K2V_OK;
}

size_t format_int64(int64_t value, char out[NUMBER_SIZE])
{
    return (size_t)snprintf(out, NUMBER_SIZE, "%lld", (long long)value);
}

/* ---- Floating point ---- */

/* strtod() and printf() use the decimal point of the locale. These two switch
 * the calling thread, and only it, to the "C" locale for a while. */
typedef struct c_locale {
    locale_t c, previous;
} c_locale;

static bool c_locale_enter(c_locale *scope)
{
    scope->c = newlocale(LC_ALL_MASK, "C", (locale_t)0);
    if (scope->c == (locale_t)0)
        return false;
    scope->previous = uselocale(scope->c);
    return true;
}

static void c_locale_leave(c_locale *scope)
{
    uselocale(scope->previous);
    freelocale(scope->c);
}

/* Skips word in any case. */
static bool skip_word(const char **s, const char *word)
{
    size_t i;

    for (i = 0; word[i] != '\0'; i++) {
        if ((*s)[i] != word[i] && (*s)[i] != word[i] - 'a' + 'A')
            return false;
    }
    *s += i;
    return true;
}

/* Skips digits, optionally with a fraction. False if there is no digit. */
static bool skip_mantissa(const char **s, bool (*digit)(char))
{
    bool any = false;

    for (; digit(**s); (*s)++)
        any = true;
    if (**s == '.')
        (*s)++;
    for (; digit(**s); (*s)++)
        any = true;
    return any;
}

static bool skip_exponent(const char **s, char mark)
{
    if (**s != mark && **s != mark - 'a' + 'A')
        return true;
    (*s)++;
    if (**s == '+' || **s == '-')
        (*s)++;
    if (!is_digit(**s))
        return false;
    while (is_digit(**s))
        (*s)++;
    return true;
}

/* Checks the form, because strtod() accepts less or more in some libraries. */
static bool is_double(const char *s, bool *finite)
{
    s = skip_spaces(s);
    if (*s == '+' || *s == '-')
        s++;
    *finite = false;
    if (skip_word(&s, "inf")) {
        skip_word(&s, "inity");
    } else if (skip_word(&s, "nan")) {
        if (*s == '(') {
            s += 1 + strspn(s + 1, "0123456789_abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ");
            if (*s++ != ')')
                return false;
        }
    } else {
        *finite = true;
        if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
            s += 2;
            if (!skip_mantissa(&s, is_hex_digit) || !skip_exponent(&s, 'p'))
                return false;
        } else if (!skip_mantissa(&s, is_digit) || !skip_exponent(&s, 'e')) {
            return false;
        }
    }
    return *skip_spaces(s) == '\0';
}

k2v_status k2v_parse_double(const char *text, double *value)
{
    c_locale scope;
    double parsed;
    bool finite;

    if (text == NULL || value == NULL)
        return K2V_ERR_ARGUMENT;
    if (!is_double(text, &finite))
        return K2V_ERR_NOT_NUMBER;
    if (!c_locale_enter(&scope))
        return K2V_ERR_MEMORY;
    parsed = strtod(text, NULL);
    c_locale_leave(&scope);
    if (finite && isinf(parsed))
        return K2V_ERR_RANGE;
    *value = parsed;
    return K2V_OK;
}

/* A decimal number: 0.d1d2d3... with "count" digits, times 10^(exponent+1). */
typedef struct decimal {
    char digits[18];
    int count;
    int exponent;
} decimal;

static bool reads_back(const decimal *d, double value)
{
    char text[NUMBER_SIZE];

    snprintf(text, sizeof text, "%c.%se%d", d->digits[0], d->digits + 1, d->exponent);
    return strtod(text, NULL) == value;
}

/*
 * The shortest decimal that reads back as value (positive and finite). For
 * every length the nearest decimal is tried. Above a power of two the doubles
 * are twice as far apart as below, so there the next decimal upwards may read
 * back although the nearest one, if it lies below, does not.
 */
static void shortest_decimal(double value, decimal *d)
{
    for (d->count = 1; d->count <= 17; d->count++) {
        char text[NUMBER_SIZE];
        int last;

        snprintf(text, sizeof text, "%.*e", d->count - 1, value);
        d->digits[0] = text[0];
        memcpy(d->digits + 1, text + 2, (size_t)d->count - 1);
        d->digits[d->count] = '\0';
        d->exponent = atoi(strchr(text, 'e') + 1);
        if (d->count == 17 || reads_back(d, value))
            return;

        /* A carry would give a shorter decimal, which has been tried. */
        last = d->count - 1;
        if (d->digits[last] != '9') {
            d->digits[last]++;
            if (reads_back(d, value))
                return;
        }
    }
}

static size_t put_decimal(const decimal *d, char *out)
{
    char *to = out;
    int i;

    if (d->exponent < -4 || d->exponent > 15) {
        *to++ = d->digits[0];
        if (d->count > 1)
            to += sprintf(to, ".%s", d->digits + 1);
        to += sprintf(to, "e%d", d->exponent);
    } else if (d->exponent < 0) {
        to += sprintf(to, "0.%.*s%s", -d->exponent - 1, "000", d->digits);
    } else {
        for (i = 0; i < d->count || i <= d->exponent; i++) {
            if (i == d->exponent + 1)
                *to++ = '.';
            *to++ = i < d->count ? d->digits[i] : '0';
        }
        *to = '\0';
    }
    return (size_t)(to - out);
}

k2v_status format_double(double value, char out[NUMBER_SIZE], size_t *length)
{
    c_locale scope;
    decimal d;
    char *to = out;

    if (isnan(value)) {
        *length = (size_t)sprintf(out, "nan");
        return K2V_OK;
    }
    if (signbit(value)) {
        *to++ = '-';
        value = -value;
    }
    if (isinf(value) || value == 0) {
        to += sprintf(to, value == 0 ? "0" : "inf");
        *length = (size_t)(to - out);
        return K2V_OK;
    }
    if (!c_locale_enter(&scope))
        return K2V_ERR_MEMORY;
    shortest_decimal(value, &d);
    c_locale_leave(&scope);
    to += put_decimal(&d, to);
    *length = (size_t)(to - out);
    return K2V_OK;
}

/* ---- Escapes ---- */

static void put(char *buffer, size_t capacity, size_t at, char c)
{
    if (at + 1 < capacity)
        buffer[at] = c;
}

static void terminate(char *buffer, size_t capacity, size_t length)
{
    if (capacity != 0)
        buffer[length < capacity ? length : capacity - 1] = '\0';
}

static const char plain_characters[] = "\\\"\n\r\t";
static const char escape_letters[] = "\\\"nrt";

size_t k2v_decode(const char *raw, size_t length, char *buffer, size_t capacity)
{
    size_t made = 0, i;

    for (i = 0; i < length; i++) {
        const char *letter = NULL;

        if (raw[i] == '\\' && i + 1 < length && raw[i + 1] != '\0')
            letter = strchr(escape_letters, raw[i + 1]);
        if (letter != NULL) {
            put(buffer, capacity, made++, plain_characters[letter - escape_letters]);
            i++;
        } else {
            put(buffer, capacity, made++, raw[i]);
            if (raw[i] == '\\' && i + 1 < length)
                put(buffer, capacity, made++, raw[++i]);
        }
    }
    terminate(buffer, capacity, made);
    return made;
}

size_t k2v_encode(const char *text, size_t length, char *buffer, size_t capacity)
{
    size_t made = 0, i;

    for (i = 0; i < length; i++) {
        const char *plain = text[i] == '\0' ? NULL : strchr(plain_characters, text[i]);

        if (plain != NULL) {
            put(buffer, capacity, made++, '\\');
            put(buffer, capacity, made++, escape_letters[plain - plain_characters]);
        } else {
            put(buffer, capacity, made++, text[i]);
        }
    }
    terminate(buffer, capacity, made);
    return made;
}

/* ---- Setters ---- */

k2v_status k2v_set_string(k2v_doc *doc, const char *key, const char *raw)
{
    piece item;

    if (doc == NULL || key == NULL || raw == NULL)
        return K2V_ERR_ARGUMENT;
    item.text = raw;
    item.length = strlen(raw);
    return document_put(doc, key, K2V_SCALAR, &item, 1);
}

k2v_status k2v_set_encoded(k2v_doc *doc, const char *key, const char *text)
{
    size_t length, encoded;
    char *raw;
    k2v_status status;

    if (doc == NULL || key == NULL || text == NULL)
        return K2V_ERR_ARGUMENT;
    length = strlen(text);
    encoded = k2v_encode(text, length, NULL, 0);
    raw = memory_resize(&doc->allocator, NULL, encoded + 1);
    if (raw == NULL)
        return K2V_ERR_MEMORY;
    k2v_encode(text, length, raw, encoded + 1);
    status = k2v_set_string(doc, key, raw);
    memory_release(&doc->allocator, raw);
    return status;
}

k2v_status k2v_set_int64(k2v_doc *doc, const char *key, int64_t value)
{
    char text[NUMBER_SIZE];

    format_int64(value, text);
    return k2v_set_string(doc, key, text);
}

k2v_status k2v_set_double(k2v_doc *doc, const char *key, double value)
{
    char text[NUMBER_SIZE];
    size_t length;
    k2v_status status = format_double(value, text, &length);

    return status == K2V_OK ? k2v_set_string(doc, key, text) : status;
}

k2v_status k2v_set_bool(k2v_doc *doc, const char *key, bool value)
{
    return k2v_set_string(doc, key, value ? "true" : "false");
}

/* Writes item i of a list as text. */
typedef k2v_status (*formatter)(const void *items, size_t i, char out[NUMBER_SIZE],
                                size_t *length);

static k2v_status int_at(const void *items, size_t i, char out[NUMBER_SIZE], size_t *length)
{
    *length = format_int64(((const int *)items)[i], out);
    return K2V_OK;
}

static k2v_status int64_at(const void *items, size_t i, char out[NUMBER_SIZE], size_t *length)
{
    *length = format_int64(((const int64_t *)items)[i], out);
    return K2V_OK;
}

static k2v_status double_at(const void *items, size_t i, char out[NUMBER_SIZE], size_t *length)
{
    return format_double(((const double *)items)[i], out, length);
}

/* With format == NULL the items are strings. */
static k2v_status set_array(k2v_doc *doc, const char *key, const void *items, size_t count,
                            formatter format)
{
    k2v_status status = K2V_OK;
    size_t size = 0, i;
    piece *pieces;
    char *room;

    if (doc == NULL || key == NULL || (items == NULL && count != 0))
        return K2V_ERR_ARGUMENT;
    if (!size_add_product(&size, count, sizeof *pieces) ||
        (format != NULL && !size_add_product(&size, count, NUMBER_SIZE)))
        return K2V_ERR_MEMORY;
    pieces = memory_resize(&doc->allocator, NULL, size);
    if (pieces == NULL)
        return K2V_ERR_MEMORY;
    room = (char *)(pieces + count);
    for (i = 0; i < count && status == K2V_OK; i++) {
        if (format != NULL) {
            pieces[i].text = room + i * NUMBER_SIZE;
            status = format(items, i, room + i * NUMBER_SIZE, &pieces[i].length);
        } else {
            pieces[i].text = ((const char *const *)items)[i];
            if (pieces[i].text == NULL)
                status = K2V_ERR_ARGUMENT;
            else
                pieces[i].length = strlen(pieces[i].text);
        }
    }
    if (status == K2V_OK)
        status = document_put(doc, key, K2V_ARRAY, pieces, count);
    memory_release(&doc->allocator, pieces);
    return status;
}

k2v_status k2v_set_strings(k2v_doc *doc, const char *key, const char *const *items, size_t count)
{
    return set_array(doc, key, items, count, NULL);
}

k2v_status k2v_set_ints(k2v_doc *doc, const char *key, const int *items, size_t count)
{
    return set_array(doc, key, items, count, int_at);
}

k2v_status k2v_set_int64s(k2v_doc *doc, const char *key, const int64_t *items, size_t count)
{
    return set_array(doc, key, items, count, int64_at);
}

k2v_status k2v_set_doubles(k2v_doc *doc, const char *key, const double *items, size_t count)
{
    return set_array(doc, key, items, count, double_at);
}
