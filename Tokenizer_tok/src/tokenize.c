/* The tokenizer. */
#include "internal.h"

#include <string.h>

/* ---- State ---- */

/* An open "{", or the opening of code in a string. */
typedef struct brace {
    const tok_string_rule *string; /* NULL for a plain "{" */
    size_t token;                  /* string: index of the part before the code */
    size_t round_depth;            /* open "(" when it was opened */
    bool is_block;                 /* and not an object literal */
} brace;

/* What the last token that is neither white space nor a comment was. */
typedef enum before {
    BEFORE_STATEMENT, /* nothing, ";", "{" or "}" of a block, "else", ... */
    BEFORE_OPERAND,   /* an operator, "(", ",": a value must follow */
    BEFORE_OPERATOR   /* a value or ")": an operator or a block may follow */
} before;

typedef struct scanner {
    const tok_rules *rules;
    const char *text;
    size_t size;
    size_t at;
    tok_allocator allocator;
    tok_status status;

    item *items;
    size_t count, capacity;
    size_t pool_size; /* bytes for all texts with their zero bytes */
    position position;
    machine machine;

    bool line_is_blank;  /* nothing but white space and comments on this line so far */
    bool line_has_comment;
    size_t pending_name; /* a name that is a function if "(" comes next */

    /* Followed only if rules->follows_brackets. */
    brace *braces;
    size_t brace_count, brace_capacity;
    bool *rounds; /* open "(": does the matching ")" end a condition? */
    size_t round_count, round_capacity;
    before before;
    bool after_control; /* the last token was "if", "while", ... */
    bool after_dot;     /* the last token was "." or "?." */
} scanner;

static bool out_of_memory(scanner *s)
{
    s->status = TOK_ERR_MEMORY;
    return false;
}

static bool is_break(char c)
{
    return c == '\n' || c == '\r';
}

/* Length of the line ending at a position: 0, 1 or 2 for CR LF. */
static size_t break_length(const scanner *s, size_t at)
{
    if (at >= s->size || !is_break(s->text[at]))
        return 0;
    return s->text[at] == '\r' && at + 1 < s->size && s->text[at + 1] == '\n' ? 2 : 1;
}

static bool has_mark(const scanner *s, size_t at, const char *mark, size_t length)
{
    size_t i;

    if (length > s->size - at)
        return false;
    for (i = 0; i < length; i++) {
        char c = s->rules->names_ignore_case ? lower(s->text[at + i]) : s->text[at + i];

        if (c != mark[i])
            return false;
    }
    return true;
}

/* First position from at on whose byte has none of the classes. */
static size_t skip_class(const scanner *s, size_t at, unsigned classes)
{
    while (at < s->size && has_class(s->rules, s->text[at], classes))
        at++;
    return at;
}

static bool is_hex_digit(char c)
{
    return (c >= '0' && c <= '9') || (lower(c) >= 'a' && lower(c) <= 'f');
}

/* Length of \uXXXX, \UXXXXXXXX or \u{X...} at a position, or 0. */
static size_t name_escape_length(const scanner *s, size_t at)
{
    size_t digits = 0, wanted, start = at + 2;
    bool braces;

    if (!s->rules->name_escapes || s->size - at < 3 || s->text[at] != '\\' ||
        lower(s->text[at + 1]) != 'u')
        return 0;
    braces = s->text[at + 1] == 'u' && s->text[start] == '{';
    if (braces)
        start++;
    wanted = s->text[at + 1] == 'U' ? 8 : 4;
    while (start + digits < s->size && (braces || digits < wanted) &&
           is_hex_digit(s->text[start + digits]))
        digits++;
    if (braces)
        return digits > 0 && start + digits < s->size && s->text[start + digits] == '}'
                   ? start + digits + 1 - at
                   : 0;
    return digits == wanted ? 2 + digits : 0;
}

static bool starts_name(const scanner *s, size_t at)
{
    return has_class(s->rules, s->text[at], STARTS_NAME) || name_escape_length(s, at) != 0;
}

/* End of the name at a position. */
static size_t find_name_end(const scanner *s, size_t at)
{
    for (;;) {
        size_t escape;

        at = skip_class(s, at, IN_NAME);
        escape = at < s->size ? name_escape_length(s, at) : 0;
        if (escape == 0)
            return at;
        at += escape;
    }
}

/* ---- Brackets and what comes before a token ---- */

static bool push_brace(scanner *s, brace added)
{
    brace *grown = memory_grow(&s->allocator, s->braces, s->brace_count, &s->brace_capacity,
                               sizeof *grown);

    if (grown == NULL)
        return out_of_memory(s);
    s->braces = grown;
    added.round_depth = s->round_count;
    s->braces[s->brace_count++] = added;
    return true;
}

static brace pop_brace(scanner *s)
{
    brace last = s->braces[--s->brace_count];

    /* Round brackets left open inside do not matter any more. */
    if (s->round_count > last.round_depth)
        s->round_count = last.round_depth;
    return last;
}

static bool follow_symbol(scanner *s, tok_type type, const char *text, size_t length)
{
    char c = length == 1 ? text[0] : '\0';
    before before_this = s->before;
    bool after_control = s->after_control;

    s->after_control = s->after_dot = false;
    s->before = BEFORE_OPERAND;
    switch (c) {
    case '(': {
        bool *grown = memory_grow(&s->allocator, s->rounds, s->round_count, &s->round_capacity,
                                  sizeof *grown);

        if (grown == NULL)
            return out_of_memory(s);
        s->rounds = grown;
        s->rounds[s->round_count++] = after_control;
        return true;
    }
    case ')': {
        size_t least = s->brace_count == 0 ? 0 : s->braces[s->brace_count - 1].round_depth;

        /* Behind a condition a statement follows. */
        s->before = s->round_count > least && s->rounds[--s->round_count] ? BEFORE_STATEMENT
                                                                         : BEFORE_OPERATOR;
        return true;
    }
    case ']':
        s->before = BEFORE_OPERATOR;
        return true;
    case '{': {
        brace added = { NULL, 0, 0, before_this != BEFORE_OPERAND };

        if (added.is_block)
            s->before = BEFORE_STATEMENT;
        return push_brace(s, added);
    }
    case '}':
        if (s->brace_count == 0 || pop_brace(s).is_block)
            s->before = BEFORE_STATEMENT;
        else
            s->before = BEFORE_OPERATOR;
        return true;
    case ';':
        s->before = BEFORE_STATEMENT;
        return true;
    default:
        break;
    }
    if (type == TOK_OPERATOR) {
        if (length == 2 && text[0] == text[1] && (c = text[0], c == '+' || c == '-'))
            s->before = before_this; /* a++ is a value, ++ alone is not */
        else if (length == 2 && memcmp(text, "=>", 2) == 0)
            s->before = BEFORE_STATEMENT;
        s->after_dot = (length == 1 && text[0] == '.') || (length == 2 && memcmp(text, "?.", 2) == 0);
    }
    return true;
}

static void follow_name(scanner *s, const word *w)
{
    unsigned meaning = w == NULL ? 0 : w->meaning;
    bool keyword = w != NULL && w->type == TOK_KEYWORD && !s->after_dot;

    s->after_control = !s->after_dot && (meaning & WORD_CONTROLS) != 0;
    s->after_dot = false;
    if ((meaning & WORD_OPENS_BLOCK) != 0 && keyword)
        s->before = BEFORE_STATEMENT;
    else if (keyword && (meaning & WORD_IS_VALUE) == 0)
        s->before = BEFORE_OPERAND;
    else
        s->before = BEFORE_OPERATOR;
}

/* ---- Tokens ---- */

/* Adds text[at .. end - 1] as a token and goes on behind it. */
static bool emit(scanner *s, tok_type type, size_t end, tok_problem problem)
{
    const char *text = s->text + s->at;
    size_t length = end - s->at;
    item *grown = memory_grow(&s->allocator, s->items, s->count, &s->capacity, sizeof *grown);
    item *added;

    if (grown == NULL || !size_add(&s->pool_size, length) || !size_add(&s->pool_size, 1)) {
        if (grown != NULL)
            s->items = grown;
        return out_of_memory(s);
    }
    s->items = grown;
    added = &s->items[s->count++];
    memset(added, 0, sizeof *added);
    added->length = length;
    added->type = (unsigned char)type;
    added->problem = (unsigned char)problem;
    position_mark(&s->position, text[0], added);
    position_advance(&s->position, text, length);
    s->at = end;
    return true;
}

/* A token that is neither white space nor a comment. */
static bool emit_solid(scanner *s, tok_type type, size_t end, tok_problem problem)
{
    if (s->pending_name != NONE) {
        if ((type == TOK_SEPARATOR || type == TOK_OPERATOR) && end - s->at == 1 &&
            s->text[s->at] == '(')
            s->items[s->pending_name].type = TOK_FUNCTION;
        s->pending_name = NONE;
    }
    s->line_is_blank = false;
    return emit(s, type, end, problem);
}

static bool emit_value(scanner *s, tok_type type, size_t end, tok_problem problem)
{
    s->before = BEFORE_OPERATOR;
    s->after_control = s->after_dot = false;
    return emit_solid(s, type, end, problem);
}

static bool emit_symbol(scanner *s, tok_type type, size_t end)
{
    const char *text = s->text + s->at;
    size_t length = end - s->at;

    if (s->rules->follows_brackets && !follow_symbol(s, type, text, length))
        return false;
    return emit_solid(s, type, end, TOK_PROBLEM_NONE);
}

static bool scan_space(scanner *s)
{
    size_t end = s->at;

    for (; end < s->size && has_class(s->rules, s->text[end], IS_SPACE); end++) {
        if (has_class(s->rules, s->text[end], IS_BREAK)) {
            s->line_is_blank = true;
            s->line_has_comment = false;
        }
    }
    if (!emit(s, TOK_SEPARATOR, end, TOK_PROBLEM_NONE))
        return false;
    s->items[s->count - 1].is_space = true;
    return true;
}

/* ---- Comments ---- */

static const tok_comment_rule *find_comment(scanner *s, size_t at)
{
    const literal *l = literal_find(s->rules, &s->rules->comments, s->text, s->size, at,
                                    &s->machine);

    return l == NULL ? NULL : l->rule;
}

/* End of the line at a position, without its line break. */
static size_t line_end(const scanner *s, size_t at, bool continues)
{
    while (at < s->size && !is_break(s->text[at])) {
        size_t next = at + 1;

        if (continues && s->text[at] == '\\')
            next += break_length(s, next);
        at = next;
    }
    return at;
}

static bool scan_comment(scanner *s, const tok_comment_rule *rule)
{
    size_t open_length = strlen(rule->open), close_length, depth = 1;
    size_t at = s->at + open_length;

    if (rule->close == NULL)
        return emit(s, TOK_COMMENT, line_end(s, at, rule->continues), TOK_PROBLEM_NONE);

    close_length = strlen(rule->close);
    while (at < s->size) {
        if (has_mark(s, at, rule->close, close_length)) {
            at += close_length;
            if (--depth == 0)
                return emit(s, TOK_COMMENT, at, TOK_PROBLEM_NONE);
        } else if (rule->nested && has_mark(s, at, rule->open, open_length)) {
            at += open_length;
            depth++;
        } else {
            at++;
        }
    }
    return emit(s, TOK_COMMENT, s->size, TOK_UNTERMINATED_COMMENT);
}

/* ---- Strings ---- */

enum { MAX_TAG = 16 }; /* the limit of the C++ standard */

typedef struct string_end {
    size_t at;
    tok_problem problem;
    bool code_follows;
} string_end;

/* Finds the end of a string whose text, after the opening mark, starts at at. */
static string_end find_string_end(const scanner *s, const tok_string_rule *rule, size_t at)
{
    size_t close_length = strlen(rule->close);
    size_t code_length = rule->code_open == NULL ? 0 : strlen(rule->code_open);
    string_end end = { s->size, TOK_UNTERMINATED_STRING, false };

    if (code_length != 0)
        end.problem = TOK_UNTERMINATED_TEMPLATE;
    while (at < s->size) {
        char c = s->text[at];

        if (rule->escape != '\0' && c == rule->escape) {
            size_t broken = break_length(s, at + 1);

            at++;
            if (broken != 0 && !rule->multiline && !rule->continues) {
                end.at = at;
                return end;
            }
            at += broken != 0 ? broken : at < s->size;
        } else if (!rule->multiline && is_break(c)) {
            end.at = at;
            return end;
        } else if (code_length != 0 && has_mark(s, at, rule->code_open, code_length)) {
            end = (string_end){ at + code_length, TOK_PROBLEM_NONE, true };
            return end;
        } else if (has_mark(s, at, rule->close, close_length)) {
            at += close_length;
            if (!rule->doubled || !has_mark(s, at, rule->close, close_length)) {
                end = (string_end){ at, TOK_PROBLEM_NONE, false };
                return end;
            }
            at += close_length;
        } else {
            at++;
        }
    }
    return end;
}

/* The same for TAG ( ... ) TAG close. */
static string_end find_tagged_end(const scanner *s, const tok_string_rule *rule, size_t at)
{
    const char *tag = s->text + at;
    size_t close_length = strlen(rule->close), length = 0;
    string_end end = { s->size, TOK_UNTERMINATED_RAW_STRING, false };

    while (length < MAX_TAG && at + length < s->size && tag[length] != '(') {
        if (has_class(s->rules, tag[length], IS_SPACE) || tag[length] == ')' ||
            tag[length] == '\\' || tag[length] == '\0')
            break;
        length++;
    }
    if (at + length == s->size || tag[length] != '(') {
        /* No valid tag: keep the damage in this line. */
        for (; at < s->size && !is_break(s->text[at]); at++) {
            if (has_mark(s, at, rule->close, close_length)) {
                at += close_length;
                break;
            }
        }
        end.at = at;
        return end;
    }
    for (at += length + 1; at < s->size; at++) {
        if (s->text[at] == ')' && s->size - at > length &&
            memcmp(s->text + at + 1, tag, length) == 0 &&
            has_mark(s, at + 1 + length, rule->close, close_length)) {
            end = (string_end){ at + 1 + length + close_length, TOK_PROBLEM_NONE, false };
            return end;
        }
    }
    return end;
}

/* The string that starts at a position, or NULL. */
static const literal *find_string(scanner *s, size_t at)
{
    return literal_find(s->rules, &s->rules->openings, s->text, s->size, at, &s->machine);
}

static string_end whole_string_end(const scanner *s, const literal *opening, size_t at)
{
    const tok_string_rule *rule = opening->rule;
    string_end end = rule->tagged ? find_tagged_end(s, rule, at + opening->length)
                                  : find_string_end(s, rule, at + opening->length);

    if (rule->suffix && end.problem == TOK_PROBLEM_NONE && !end.code_follows &&
        end.at < s->size && has_class(s->rules, s->text[end.at], STARTS_NAME))
        end.at = skip_class(s, end.at, IN_NAME);
    return end;
}

/* Adds a string, or a part of one. With code behind it a brace is opened. */
static bool emit_string(scanner *s, const tok_string_rule *rule, string_end end)
{
    if (end.code_follows) {
        brace added = { rule, s->count, 0, false };

        if (!emit_solid(s, TOK_STRING, end.at, end.problem) || !push_brace(s, added))
            return false;
        s->before = BEFORE_OPERAND;
        s->after_control = s->after_dot = false;
        return true;
    }
    return emit_value(s, TOK_STRING, end.at, end.problem);
}

/* ---- Directives ---- */

static bool is_path_word(const scanner *s, const tok_directive_rule *rule, size_t at, size_t end)
{
    size_t i;

    for (i = 0; i < rule->path_words.count; i++) {
        const char *w = rule->path_words.items[i];

        if (strlen(w) == end - at && memcmp(w, s->text + at, end - at) == 0)
            return true;
    }
    return false;
}

static size_t find_number_end(scanner *s, size_t at, bool *malformed);

/*
 * Finds the end of a directive or of its part before a comment. Strings,
 * numbers and names are stepped over as a whole, because a comment cannot
 * start inside them.
 */
static size_t directive_part_end(scanner *s, const tok_directive_rule *rule, size_t at,
                                 bool *path_allowed, tok_problem *problem,
                                 const tok_comment_rule **comment)
{
    const tok_rules *rules = s->rules;
    bool path = false; /* directly behind a path word */

    *comment = NULL;
    while (at < s->size && !is_break(s->text[at])) {
        char c = s->text[at];
        const literal *opening;
        bool malformed;
        size_t end;

        if (rule->continues && c == '\\' && break_length(s, at + 1) != 0) {
            at += 1 + break_length(s, at + 1);
            continue;
        }
        if (!rule->has_comments) {
            at++;
            continue;
        }
        *comment = find_comment(s, at);
        if (*comment != NULL)
            return at;
        if (path && c == '<') {
            for (end = at; end < s->size && !is_break(s->text[end]) && s->text[end] != '>'; end++)
                continue;
            path = false;
            if (end < s->size && s->text[end] == '>') {
                at = end + 1;
                continue;
            }
            *path_allowed = false; /* there is no ">" in the rest of the line */
        }
        opening = find_string(s, at);
        if (opening != NULL) {
            string_end string = whole_string_end(s, opening, at);

            /* An apostrophe in "#error don't" is no mistake, but a string that
             * swallows the following lines is one. */
            if (string.problem != TOK_PROBLEM_NONE && string.at == s->size &&
                line_end(s, at, rule->continues) != s->size)
                *problem = string.problem;
            at = string.at;
            path = false;
            continue;
        }
        end = find_number_end(s, at, &malformed);
        if (end != NONE) {
            at = end;
            path = false;
        } else if (has_class(rules, c, STARTS_NAME)) {
            end = skip_class(s, at, IN_NAME);
            path = *path_allowed && is_path_word(s, rule, at, end);
            at = end;
        } else {
            path = path && (c == '(' || has_class(rules, c, IS_SPACE));
            at++;
        }
    }
    return at;
}

static bool scan_directive(scanner *s, const literal *mark)
{
    const tok_directive_rule *rule = mark->rule;
    size_t start = s->at + mark->length;
    bool path_allowed = rule->path_words.count != 0;

    for (;;) {
        const tok_comment_rule *comment;
        tok_problem problem = TOK_PROBLEM_NONE;
        size_t end = directive_part_end(s, rule, start, &path_allowed, &problem, &comment);

        if (end != s->at) {
            if (skip_class(s, s->at, IS_SPACE) < end) {
                if (!emit_solid(s, TOK_PREPROCESSOR, end, problem))
                    return false;
            } else if (comment == NULL) {
                return true; /* white space up to the line break belongs together */
            } else if (!scan_space(s)) {
                return false;
            }
        }
        if (comment == NULL)
            return true;
        if (!scan_comment(s, comment))
            return false;
        if (comment->close == NULL)
            return true;
        start = s->at;
    }
}

/* ---- Numbers, names and the rest ---- */

/* End of the number that starts at a position, or NONE. */
static size_t find_number_end(scanner *s, size_t at, bool *malformed)
{
    const tok_rules *rules = s->rules;
    const number_rule *best = NULL;
    size_t length = 0, i, end, tail;

    if (!has_class(rules, s->text[at], MAYBE_NUMBER))
        return NONE;
    for (i = 0; i < rules->number_count; i++) {
        const number_rule *rule = &rules->numbers[i];
        size_t matched;

        if (!byte_set_has(&rule->pattern.first, (unsigned char)s->text[at]))
            continue;
        matched = pattern_match(&rule->pattern, &s->machine, s->text, s->size, at);
        if (matched != NONE && (best == NULL || matched > length)) {
            best = rule;
            length = matched;
        }
    }
    if (best == NULL)
        return NONE;
    *malformed = best->has_valid &&
                 !pattern_match_all(&best->valid, &s->machine, s->text + at, length);

    /* A name cannot start directly behind a number. */
    end = at + length;
    tail = skip_class(s, end, IN_NAME);
    if (tail != end && rules->number_then_keyword) {
        const word *w = word_find(rules, s->text + end, tail - end);

        if (w != NULL && w->type != TOK_TYPE && w->type != TOK_VARIABLE)
            return end;
    }
    if (tail != end)
        *malformed = true;
    return tail;
}

/* A pattern of the caller. Returns false if none fits. */
static bool find_pattern(scanner *s, tok_type *type, size_t *end)
{
    const tok_rules *rules = s->rules;
    size_t length = 0, i;

    for (i = 0; i < rules->pattern_count; i++) {
        const pattern_rule *rule = &rules->patterns[i];
        size_t matched;

        if (!byte_set_has(&rule->pattern.first, (unsigned char)s->text[s->at]))
            continue;
        matched = pattern_match(&rule->pattern, &s->machine, s->text, s->size, s->at);
        if (matched != NONE && matched > length) {
            length = matched;
            *type = rule->type;
        }
    }
    *end = s->at + length;
    return length != 0;
}

static bool scan_name(scanner *s, size_t end)
{
    const word *w = word_find(s->rules, s->text + s->at, end - s->at);
    tok_type type = w == NULL ? TOK_VARIABLE : w->type;

    if (type == TOK_OPERATOR || type == TOK_SEPARATOR)
        return emit_symbol(s, type, end);
    if (s->rules->follows_brackets)
        follow_name(s, w);
    if (!emit_solid(s, type, end, TOK_PROBLEM_NONE))
        return false;
    if (type == TOK_VARIABLE)
        s->pending_name = s->count - 1;
    return true;
}

static bool scan_regex(scanner *s)
{
    bool in_class = false;
    size_t at = s->at + 1;

    for (; at < s->size && !is_break(s->text[at]); at++) {
        char c = s->text[at];

        if (c == '\\' && at + 1 < s->size && !is_break(s->text[at + 1])) {
            at++;
        } else if (c == '[') {
            in_class = true;
        } else if (c == ']') {
            in_class = false;
        } else if (c == '/' && !in_class) {
            return emit_value(s, TOK_STRING, skip_class(s, at + 1, IN_NAME), TOK_PROBLEM_NONE);
        }
    }
    return emit_value(s, TOK_STRING, at, TOK_UNTERMINATED_REGEX);
}

/* A byte that fits no rule; it joins others directly before it. */
static bool scan_unknown(scanner *s)
{
    item *last = s->count == 0 ? NULL : &s->items[s->count - 1];

    if (last == NULL || last->problem != TOK_UNKNOWN_CHARACTER)
        return emit_value(s, TOK_VARIABLE, s->at + 1, TOK_UNKNOWN_CHARACTER);
    if (!size_add(&s->pool_size, 1))
        return out_of_memory(s);
    last->length++;
    position_advance(&s->position, s->text + s->at, 1);
    s->at++;
    return true;
}

static bool scan_token(scanner *s)
{
    const tok_rules *rules = s->rules;
    char c = s->text[s->at];
    const tok_comment_rule *comment;
    const literal *found;
    tok_type type;
    bool malformed;
    size_t end;

    if (c == '}' && s->brace_count != 0 && s->braces[s->brace_count - 1].string != NULL) {
        const tok_string_rule *rule = pop_brace(s).string;

        return emit_string(s, rule, find_string_end(s, rule, s->at + 1));
    }
    if (has_class(rules, c, IS_SPACE))
        return scan_space(s);
    if ((comment = find_comment(s, s->at)) != NULL) {
        s->line_has_comment = true;
        return scan_comment(s, comment);
    }
    if (s->line_is_blank) {
        found = literal_find(rules, &rules->directives, s->text, s->size, s->at, &s->machine);
        if (found != NULL && (!s->line_has_comment ||
                              ((const tok_directive_rule *)found->rule)->has_comments))
            return scan_directive(s, found);
    }
    /* Like white space this neither ends a line nor stands between a name and
     * its "(". */
    if (c == '\\' && rules->joins_lines && break_length(s, s->at + 1) != 0)
        return emit(s, TOK_SEPARATOR, s->at + 1 + break_length(s, s->at + 1), TOK_PROBLEM_NONE);
    if ((found = find_string(s, s->at)) != NULL)
        return emit_string(s, found->rule, whole_string_end(s, found, s->at));
    if (has_class(rules, c, MAYBE_PATTERN) && find_pattern(s, &type, &end))
        return emit_value(s, type, end, TOK_PROBLEM_NONE);
    if ((end = find_number_end(s, s->at, &malformed)) != NONE)
        return emit_value(s, TOK_NUMBER, end, malformed ? TOK_MALFORMED_NUMBER : TOK_PROBLEM_NONE);
    if (starts_name(s, s->at))
        return scan_name(s, find_name_end(s, s->at));
    if (has_class(rules, c, MARKS_NAME) && s->at + 1 < s->size && starts_name(s, s->at + 1))
        return scan_name(s, find_name_end(s, s->at + 1));
    if (c == '/' && rules->has_regex && s->before != BEFORE_OPERATOR)
        return scan_regex(s);
    found = literal_find(rules, &rules->symbols, s->text, s->size, s->at, &s->machine);
    if (found != NULL)
        return emit_symbol(s, found->type, s->at + found->length);
    return scan_unknown(s);
}

/* ---- The result ---- */

/* Copies all texts, each followed by a zero byte, into one block. */
static bool take_texts(scanner *s, tok_list *list)
{
    char *to = memory_resize(&s->allocator, NULL, s->pool_size);
    const char *from = s->text;
    size_t i;

    if (to == NULL)
        return out_of_memory(s);
    list->pool = to;
    for (i = 0; i < s->count; i++) {
        item *token = &s->items[i];

        token->text = to;
        memcpy(to, from, token->length);
        to[token->length] = '\0';
        to += token->length + 1;
        from += token->length;
    }
    return true;
}

static bool take_diagnostics(scanner *s, tok_list *list)
{
    size_t count = 0, size = 0, i;

    for (i = 0; i < s->count; i++)
        count += s->items[i].problem != TOK_PROBLEM_NONE;
    if (count == 0)
        return true;
    if (size_add_product(&size, count, sizeof *list->diagnostics))
        list->diagnostics = memory_resize(&s->allocator, NULL, size);
    if (list->diagnostics == NULL)
        return out_of_memory(s);
    for (i = 0; i < s->count; i++) {
        const item *token = &s->items[i];
        tok_problem problem = (tok_problem)token->problem;

        if (problem != TOK_PROBLEM_NONE)
            list->diagnostics[list->diagnostic_count++] =
                (tok_diagnostic){ problem, token->offset, token->line, token->column,
                                  problem_text(problem) };
    }
    return true;
}

tok_status tok_tokenize(const tok_rules *rules, const char *text, size_t length,
                        const tok_allocator *allocator, tok_list **out)
{
    scanner s = { 0 };
    tok_list *list;
    size_t i;

    if (out == NULL)
        return TOK_ERR_ARGUMENT;
    *out = NULL;
    if (rules == NULL || (text == NULL && length != 0))
        return TOK_ERR_ARGUMENT;
    if (length == TOK_ZERO_TERMINATED)
        length = strlen(text);

    s.rules = rules;
    s.text = text;
    s.size = length;
    s.allocator = memory_allocator(allocator);
    s.status = tok_list_new(allocator, &list);
    if (s.status != TOK_OK)
        return s.status;
    s.line_is_blank = true;
    s.pending_name = NONE;
    position_start(&s.position);

    if (!machine_new(&s.allocator, rules->largest_pattern, &s.machine))
        out_of_memory(&s);
    else if (length >= BOM_LENGTH && memcmp(text, BOM, BOM_LENGTH) == 0)
        emit(&s, TOK_SEPARATOR, BOM_LENGTH, TOK_PROBLEM_NONE);
    while (s.status == TOK_OK && s.at < s.size)
        scan_token(&s);

    /* Code in a string that was never closed. */
    for (i = 0; i < s.brace_count; i++) {
        if (s.braces[i].string != NULL)
            s.items[s.braces[i].token].problem = TOK_UNTERMINATED_TEMPLATE;
    }
    if (s.status == TOK_OK && s.count != 0 && take_texts(&s, list))
        take_diagnostics(&s, list);

    list->items = s.items;
    list->capacity = s.capacity;
    list->gap_start = s.count;
    list->gap_end = s.capacity;
    machine_free(&s.allocator, &s.machine);
    memory_release(&s.allocator, s.braces);
    memory_release(&s.allocator, s.rounds);
    if (s.status != TOK_OK)
        tok_list_free(&list);
    *out = list;
    return s.status;
}
