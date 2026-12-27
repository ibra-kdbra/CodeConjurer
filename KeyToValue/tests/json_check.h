/* Decides whether a text is one valid JSON value in valid UTF-8. Written only
 * for the tests and independent of the code that writes the JSON. */
#ifndef JSON_CHECK_H
#define JSON_CHECK_H

#include <stdbool.h>
#include <stddef.h>
#include <string.h>

typedef struct json_reader {
    const unsigned char *at, *end;
    int depth;
} json_reader;

static inline void json_space(json_reader *r)
{
    while (r->at < r->end && memchr(" \t\r\n", *r->at, 4) != NULL)
        r->at++;
}

static inline bool json_take(json_reader *r, unsigned char c)
{
    if (r->at == r->end || *r->at != c)
        return false;
    r->at++;
    return true;
}

static inline bool json_utf8(json_reader *r)
{
    unsigned char c = *r->at++;
    unsigned char low = 0x80, high = 0xBF;
    int more;

    if (c < 0x80)
        return true;
    if (c < 0xC2 || c > 0xF4)
        return false;
    more = c < 0xE0 ? 1 : c < 0xF0 ? 2 : 3;
    if (c == 0xE0)
        low = 0xA0;
    if (c == 0xED)
        high = 0x9F;
    if (c == 0xF0)
        low = 0x90;
    if (c == 0xF4)
        high = 0x8F;
    for (; more > 0; more--) {
        if (r->at == r->end || *r->at < low || *r->at > high)
            return false;
        r->at++;
        low = 0x80;
        high = 0xBF;
    }
    return true;
}

static inline bool json_string(json_reader *r)
{
    int i;

    if (!json_take(r, '"'))
        return false;
    while (r->at < r->end && *r->at != '"') {
        if (*r->at < 0x20)
            return false;
        if (*r->at != '\\') {
            if (!json_utf8(r))
                return false;
            continue;
        }
        if (++r->at == r->end)
            return false;
        if (*r->at == 'u') {
            for (i = 1; i <= 4; i++) {
                if (r->at + i >= r->end || r->at[i] == '\0' ||
                    strchr("0123456789abcdefABCDEF", r->at[i]) == NULL)
                    return false;
            }
            r->at += 5;
        } else if (*r->at != '\0' && strchr("\"\\/bfnrt", *r->at) != NULL) {
            r->at++;
        } else {
            return false;
        }
    }
    return json_take(r, '"');
}

static inline bool json_value(json_reader *r)
{
    bool good = false;

    json_space(r);
    if (r->at == r->end || ++r->depth > 50)
        return false;
    if (*r->at == '{' || *r->at == '[') {
        unsigned char close = *r->at++ == '{' ? '}' : ']';

        json_space(r);
        good = json_take(r, close);
        while (!good) {
            json_space(r);
            if (close == '}') {
                if (!json_string(r))
                    return false;
                json_space(r);
                if (!json_take(r, ':'))
                    return false;
            }
            if (!json_value(r))
                return false;
            json_space(r);
            good = json_take(r, close);
            if (!good && !json_take(r, ','))
                return false;
        }
    } else if (*r->at == '"') {
        good = json_string(r);
    } else if (r->end - r->at >= 4 && memcmp(r->at, "true", 4) == 0) {
        r->at += 4;
        good = true;
    } else if (r->end - r->at >= 5 && memcmp(r->at, "false", 5) == 0) {
        r->at += 5;
        good = true;
    } else if (*r->at >= '1' && *r->at <= '9') {
        while (r->at < r->end && *r->at >= '0' && *r->at <= '9')
            r->at++;
        good = true;
    } else {
        good = json_take(r, '0'); /* the tools write no other values */
    }
    r->depth--;
    return good;
}

static inline bool json_is_valid(const char *text, size_t length)
{
    json_reader r = { (const unsigned char *)text, (const unsigned char *)text + length, 0 };

    if (!json_value(&r))
        return false;
    json_space(&r);
    return r.at == r.end;
}

#endif
