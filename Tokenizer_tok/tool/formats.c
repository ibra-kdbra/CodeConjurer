#include "formats.h"

#include <string.h>

/* ---- Lines ---- */

/* Length of the text up to the next line break, and of that break. */
static size_t line_part(const char *text, size_t length, size_t *break_length)
{
    size_t i;

    *break_length = 0;
    for (i = 0; i < length; i++) {
        if (text[i] == '\n' || text[i] == '\r') {
            *break_length = text[i] == '\r' && i + 1 < length && text[i + 1] == '\n' ? 2 : 1;
            break;
        }
    }
    return i;
}

/* Number of lines; a line break at the very end does not start another one. */
static size_t count_lines(const tok_list *list)
{
    size_t count = tok_count(list), lines, break_length, part;
    tok_token last;

    if (count == 0 || tok_get(list, count - 1, &last) != TOK_OK)
        return 0;
    lines = last.line;
    while (part = line_part(last.text, last.length, &break_length),
           part + break_length < last.length) {
        last.text += part + break_length;
        last.length -= part + break_length;
        lines++;
    }
    return lines;
}

static int digits_of(size_t number)
{
    int digits = 1;

    for (; number > 9; number /= 10)
        digits++;
    return digits;
}

/* ---- Terminal ---- */

static const char *ansi_colour(const tok_token *token)
{
    static const char *const colours[TOK_TYPE_COUNT] = {
        [TOK_COMMENT] = "\033[90m",  [TOK_PREPROCESSOR] = "\033[35m",
        [TOK_OPERATOR] = "\033[33m", [TOK_NUMBER] = "\033[36m",
        [TOK_STRING] = "\033[32m",   [TOK_TYPE] = "\033[34m",
        [TOK_KEYWORD] = "\033[1;34m", [TOK_FUNCTION] = "\033[1m",
    };

    if (token->malformed)
        return "\033[4;31m";
    return colours[token->type];
}

void write_ansi(const tok_list *list, const output_options *options, FILE *out)
{
    size_t lines = options->line_numbers ? count_lines(list) : 0, line = 1, i;
    int width = digits_of(lines);
    bool at_line_start = true;
    tok_token token;

    for (i = 0; tok_get(list, i, &token) == TOK_OK; i++) {
        const char *colour = options->colour ? ansi_colour(&token) : NULL;
        const char *text = token.text;
        size_t left = token.length;

        /* A token over several lines is coloured line by line. */
        while (left > 0) {
            size_t break_length, part = line_part(text, left, &break_length);

            if (at_line_start && options->line_numbers)
                fprintf(out, options->colour ? "\033[90m%*zu\033[0m  " : "%*zu  ", width, line);
            at_line_start = false;
            if (part > 0) {
                if (colour != NULL)
                    fputs(colour, out);
                fwrite(text, 1, part, out);
                if (colour != NULL)
                    fputs("\033[0m", out);
            }
            if (break_length > 0) {
                fwrite(text + part, 1, break_length, out);
                line++;
                at_line_start = true;
            }
            text += part + break_length;
            left -= part + break_length;
        }
    }
}

/* ---- Characters ---- */

/* Length of the valid UTF-8 sequence at s, or 0. */
static size_t utf8_length(const unsigned char *s, size_t left)
{
    unsigned long code;
    size_t length, i;

    if (s[0] < 0x80)
        return 1;
    if (s[0] >= 0xC2 && s[0] <= 0xDF)
        length = 2;
    else if ((s[0] & 0xF0) == 0xE0)
        length = 3;
    else if (s[0] >= 0xF0 && s[0] <= 0xF4)
        length = 4;
    else
        return 0;
    if (length > left)
        return 0;
    code = s[0] & (0xFFu >> (length + 1));
    for (i = 1; i < length; i++) {
        if ((s[i] & 0xC0) != 0x80)
            return 0;
        code = code << 6 | (s[i] & 0x3F);
    }
    if ((length == 3 && code < 0x800) || (length == 4 && code < 0x10000) || code > 0x10FFFF ||
        (code >= 0xD800 && code <= 0xDFFF))
        return 0;
    return length;
}

/* ---- HTML ---- */

/* Writes one line of text that can appear between tags and in attributes. */
static void put_html(const char *text, size_t length, FILE *out)
{
    const unsigned char *s = (const unsigned char *)text;

    while (length > 0) {
        size_t taken = utf8_length(s, length);

        if (taken == 0) {
            fputs("\xEF\xBF\xBD", out); /* U+FFFD */
            taken = 1;
        } else if (*s == '&') {
            fputs("&amp;", out);
        } else if (*s == '<') {
            fputs("&lt;", out);
        } else if (*s == '>') {
            fputs("&gt;", out);
        } else if (*s == '"') {
            fputs("&quot;", out);
        } else if ((*s < 0x20 && *s != '\t') || *s == 0x7F) {
            /* HTML forbids control characters; Unicode has pictures of them,
             * U+2400 to U+2421. */
            fputs("\xE2\x90", out);
            putc(*s == 0x7F ? 0xA1 : 0x80 + *s, out);
        } else {
            fwrite(s, 1, taken, out);
        }
        s += taken;
        length -= taken;
    }
}

static const char html_style[] =
    "body { margin: 0; background: #fff; color: #202428; }\n"
    "pre { margin: 0; padding: 1em; font: 14px/1.45 monospace; tab-size: 4; }\n"
    ".line { color: #6a6f76; user-select: none; }\n"
    ".comment { color: #59695a; font-style: italic; }\n"
    ".preprocessor { color: #7a3e9d; }\n"
    ".operator { color: #86480a; }\n"
    ".number { color: #0b5b9e; }\n"
    ".string { color: #1b683a; }\n"
    ".type { color: #00646e; }\n"
    ".keyword { color: #a8231c; font-weight: bold; }\n"
    ".function { font-weight: bold; }\n"
    ".malformed { background: #ffe3df; text-decoration: wavy underline #a8231c; }\n"
    "@media (prefers-color-scheme: dark) {\n"
    "body { background: #16181d; color: #e4e6ea; }\n"
    ".line { color: #8f959e; }\n"
    ".comment { color: #9aab9b; }\n"
    ".preprocessor { color: #cfa6f0; }\n"
    ".operator { color: #f0b070; }\n"
    ".number { color: #8cc4ff; }\n"
    ".string { color: #93d6a0; }\n"
    ".type { color: #6fd0d8; }\n"
    ".keyword { color: #ff9a90; }\n"
    ".malformed { background: #552222; text-decoration-color: #ff9a90; }\n"
    "}\n";

void write_html(const tok_list *list, const output_options *options, FILE *out)
{
    size_t lines = options->line_numbers ? count_lines(list) : 0, line = 1, next_problem = 0, i;
    int width = digits_of(lines);
    bool at_line_start = true;
    tok_token token;

    fputs("<!DOCTYPE html>\n<html lang=\"en\">\n<head>\n<meta charset=\"utf-8\">\n<title>", out);
    put_html(options->file, strlen(options->file), out);
    fputs("</title>\n<style>\n", out);
    fputs(html_style, out);
    fputs("</style>\n</head>\n<body>\n<pre><code>", out);

    for (i = 0; tok_get(list, i, &token) == TOK_OK; i++) {
        const char *text = token.text;
        size_t left = token.length;
        bool tagged = !token.is_space && (token.malformed || (token.type != TOK_SEPARATOR &&
                                                              token.type != TOK_VARIABLE));
        tok_diagnostic problem = { TOK_PROBLEM_NONE, 0, 0, 0, "" };

        if (token.malformed)
            tok_diagnostic_at(list, next_problem++, &problem);
        /* Spans do not go beyond a line, so that lines can be cut out. */
        while (left > 0) {
            size_t break_length, part = line_part(text, left, &break_length);

            if (at_line_start && options->line_numbers)
                fprintf(out, "<span class=\"line\">%*zu  </span>", width, line);
            at_line_start = false;
            if (part > 0) {
                if (tagged) {
                    fprintf(out, "<span class=\"%s%s\"", tok_type_name(token.type),
                            token.malformed ? " malformed" : "");
                    if (token.malformed)
                        fprintf(out, " title=\"%s\"", problem.message);
                    putc('>', out);
                }
                put_html(text, part, out);
                if (tagged)
                    fputs("</span>", out);
            }
            if (break_length > 0) {
                putc('\n', out);
                line++;
                at_line_start = true;
            }
            text += part + break_length;
            left -= part + break_length;
        }
    }
    fputs("</code></pre>\n</body>\n</html>\n", out);
}

/* ---- JSON ---- */

/* Returns false if bytes had to be replaced because they are not UTF-8. */
static bool put_json(const char *text, size_t length, FILE *out)
{
    const unsigned char *s = (const unsigned char *)text;
    bool exact = true;

    putc('"', out);
    while (length > 0) {
        size_t taken = utf8_length(s, length);

        if (taken == 0) {
            fputs("\\ufffd", out);
            exact = false;
            taken = 1;
        } else if (*s == '\n') {
            fputs("\\n", out);
        } else if (*s == '\t') {
            fputs("\\t", out);
        } else if (*s < 0x20 || *s == 0x7F) {
            fprintf(out, "\\u%04x", *s);
        } else {
            if (*s == '"' || *s == '\\')
                putc('\\', out);
            fwrite(s, 1, taken, out);
        }
        s += taken;
        length -= taken;
    }
    putc('"', out);
    return exact;
}

void write_json(const tok_list *list, const output_options *options, FILE *out)
{
    const char *separator = "\n";
    tok_diagnostic problem;
    tok_token token;
    size_t i;

    fprintf(out, "{\"language\": \"%s\", \"tokens\": [", options->language->name);
    for (i = 0; tok_get(list, i, &token) == TOK_OK; i++) {
        fprintf(out, "%s  {\"type\": \"%s\", \"text\": ", separator, tok_type_name(token.type));
        if (!put_json(token.text, token.length, out))
            fputs(", \"exact\": false", out);
        fprintf(out,
                ", \"offset\": %zu, \"length\": %zu, \"line\": %zu, \"column\": %zu, "
                "\"malformed\": %s}",
                token.offset, token.length, token.line, token.column,
                token.malformed ? "true" : "false");
        separator = ",\n";
    }
    fputs("\n], \"diagnostics\": [", out);
    separator = "\n";
    for (i = 0; tok_diagnostic_at(list, i, &problem) == TOK_OK; i++) {
        fprintf(out,
                "%s  {\"line\": %zu, \"column\": %zu, \"offset\": %zu, \"message\": \"%s\"}",
                separator, problem.line, problem.column, problem.offset, problem.message);
        separator = ",\n";
    }
    fputs("\n]}\n", out);
}
