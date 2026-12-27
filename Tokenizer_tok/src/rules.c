/* Checking a language table and preparing it for the tokenizer. */
#include "internal.h"

#include <stdlib.h>
#include <string.h>

/* ---- Memory that lives as long as the rules ---- */

struct arena_block {
    arena_block *next;
    size_t size;
    max_align_t data[];
};

enum { ARENA_BLOCK = 8192 };

static void *arena_take(tok_rules *rules, size_t size)
{
    size_t rounded = size, total = sizeof(arena_block);
    arena_block *block;

    if (!size_add(&rounded, sizeof(max_align_t) - 1))
        return NULL;
    rounded -= rounded % sizeof(max_align_t);
    if (rules->blocks == NULL || rules->block_left < rounded) {
        size_t payload = rounded > ARENA_BLOCK ? rounded : ARENA_BLOCK;

        if (!size_add(&total, payload))
            return NULL;
        block = memory_resize(&rules->allocator, NULL, total);
        if (block == NULL)
            return NULL;
        block->next = rules->blocks;
        block->size = payload;
        rules->blocks = block;
        rules->block_left = payload;
    }
    block = rules->blocks;
    rules->block_left -= rounded;
    return (char *)block->data + (block->size - rules->block_left - rounded);
}

/* ---- The job of building rules ---- */

typedef struct builder {
    tok_rules *rules;
    const tok_language *language;
    tok_rule_error error;
    tok_status status;
} builder;

static bool mistake(builder *b, tok_rule_group group, size_t index, tok_rule_reason reason)
{
    b->status = TOK_ERR_RULES;
    b->error = (tok_rule_error){ group, index, 0, false, reason };
    return false;
}

static bool no_memory(builder *b)
{
    b->status = TOK_ERR_MEMORY;
    return false;
}

static void *take_array(builder *b, size_t count, size_t size)
{
    size_t total = 0;
    void *array = size_add_product(&total, count, size) ? arena_take(b->rules, total) : NULL;

    if (array == NULL)
        no_memory(b);
    else
        memset(array, 0, total);
    return array;
}

static const char *copy_text(builder *b, const char *text, size_t length, bool to_lower)
{
    char *copy = arena_take(b->rules, length + 1);
    size_t i;

    if (copy == NULL) {
        no_memory(b);
        return NULL;
    }
    for (i = 0; i < length; i++)
        copy[i] = to_lower ? lower(text[i]) : text[i];
    copy[length] = '\0';
    return copy;
}

static bool is_empty(const char *text)
{
    return text == NULL || text[0] == '\0';
}

/* A mark that is searched for at the start of a token. */
static bool check_mark(builder *b, tok_rule_group group, size_t index, const char *text)
{
    if (is_empty(text))
        return mistake(b, group, index, TOK_RULE_EMPTY_ENTRY);
    if (has_class(b->rules, text[0], IS_SPACE))
        return mistake(b, group, index, TOK_RULE_SPACE_FIRST);
    return true;
}

static bool check_words(builder *b, tok_rule_group group, const tok_words *words)
{
    size_t i;

    if (words->count != 0 && words->items == NULL)
        return mistake(b, group, 0, TOK_RULE_MISSING_LIST);
    for (i = 0; i < words->count; i++) {
        if (is_empty(words->items[i]))
            return mistake(b, group, i, TOK_RULE_EMPTY_ENTRY);
    }
    return true;
}

static bool is_name(const tok_rules *rules, const char *text)
{
    size_t i = has_class(rules, text[0], MARKS_NAME) && !has_class(rules, text[0], STARTS_NAME);

    if (!has_class(rules, text[i], STARTS_NAME))
        return false;
    while (has_class(rules, text[i], IN_NAME))
        i++;
    return text[i] == '\0';
}

/* ---- Bytes ---- */

static void add_class(tok_rules *rules, const char *bytes, unsigned classes)
{
    for (; bytes != NULL && *bytes != '\0'; bytes++)
        rules->classes[(unsigned char)*bytes] |= (unsigned char)classes;
}

static void build_classes(builder *b)
{
    tok_rules *rules = b->rules;
    unsigned c;

    add_class(rules, " \t\f\v", IS_SPACE);
    add_class(rules, "\r\n", IS_SPACE | IS_BREAK);
    add_class(rules, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_",
              STARTS_NAME | IN_NAME);
    add_class(rules, "0123456789", IN_NAME);
    for (c = 0x80; c <= 0xFF; c++)
        rules->classes[c] = STARTS_NAME | IN_NAME;
    add_class(rules, b->language->name_extra, STARTS_NAME | IN_NAME);
    add_class(rules, b->language->name_marks, MARKS_NAME);
}

/* ---- Literals ---- */

/* Adds prefix + text. The table has room for it. */
static bool add_literal(builder *b, literal_table *table, const char *prefix, const char *text,
                        bool ignore_case, literal added)
{
    size_t prefix_length = strlen(prefix), length = strlen(text);
    char *joined = arena_take(b->rules, prefix_length + length + 1);
    size_t i;

    if (joined == NULL)
        return no_memory(b);
    memcpy(joined, prefix, prefix_length);
    memcpy(joined + prefix_length, text, length + 1);
    added.length = prefix_length + length;
    for (i = 0; ignore_case && i < added.length; i++)
        joined[i] = lower(joined[i]);
    added.text = joined;
    added.ignore_case = ignore_case;
    added.whole_name = has_class(b->rules, joined[added.length - 1], IN_NAME);
    added.order = table->count;
    table->items[table->count++] = added;
    return true;
}

static int compare_literals(const void *left, const void *right)
{
    const literal *l = left, *r = right;
    unsigned char l_first = (unsigned char)lower(l->text[0]);
    unsigned char r_first = (unsigned char)lower(r->text[0]);

    if (l_first != r_first)
        return l_first < r_first ? -1 : 1;
    if (l->length != r->length)
        return l->length > r->length ? -1 : 1;
    return l->order < r->order ? -1 : l->order > r->order;
}

static void finish_table(literal_table *table)
{
    size_t i, b;

    if (table->count != 0)
        qsort(table->items, table->count, sizeof *table->items, compare_literals);
    for (i = 0, b = 0; b < 256; b++) {
        table->first[b] = i;
        while (i < table->count && (unsigned char)lower(table->items[i].text[0]) == b)
            i++;
    }
    table->first[256] = i;
}

static bool texts_match(const char *text, const char *literal, size_t length, bool ignore_case)
{
    size_t i;

    if (!ignore_case)
        return memcmp(text, literal, length) == 0;
    for (i = 0; i < length; i++) {
        if (lower(text[i]) != literal[i])
            return false;
    }
    return true;
}

/* Is this the start of the text, or directly behind its byte order mark? */
static bool is_text_start(const char *text, size_t at)
{
    return at == 0 || (at == BOM_LENGTH && memcmp(text, BOM, BOM_LENGTH) == 0);
}

const literal *literal_find(const tok_rules *rules, const literal_table *table, const char *text,
                            size_t size, size_t at, machine *m)
{
    size_t bucket = (unsigned char)lower(text[at]);
    const literal *l = table->items + table->first[bucket];
    const literal *end = table->items + table->first[bucket + 1];

    for (; l != end; l++) {
        size_t after = at + l->length;

        if (l->length > size - at || !texts_match(text + at, l->text, l->length, l->ignore_case))
            continue;
        if (l->whole_name && after < size && has_class(rules, text[after], IN_NAME))
            continue;
        if (l->start_only && !is_text_start(text, at))
            continue;
        if (l->unless != NULL && pattern_match(l->unless, m, text, size, after) != NONE)
            continue;
        return l;
    }
    return NULL;
}

/* ---- Words ---- */

static int compare_words(const void *left, const void *right)
{
    const word *l = left, *r = right;
    int order;

    if (l->length != r->length)
        return l->length < r->length ? -1 : 1;
    order = memcmp(l->text, r->text, l->length);
    if (order != 0)
        return order;
    return l->order < r->order ? -1 : l->order > r->order;
}

const word *word_find(const tok_rules *rules, const char *text, size_t length)
{
    size_t low = 0, high = rules->word_count;

    while (low < high) {
        size_t middle = low + (high - low) / 2, i;
        const word *w = &rules->words[middle];
        int order = 0;

        if (length != w->length) {
            order = length < w->length ? -1 : 1;
        } else {
            for (i = 0; i < length && order == 0; i++) {
                char c = rules->names_ignore_case ? lower(text[i]) : text[i];

                order = (unsigned char)c - (unsigned char)w->text[i];
            }
        }
        if (order == 0)
            return w;
        if (order < 0)
            high = middle;
        else
            low = middle + 1;
    }
    return NULL;
}

static bool add_word(builder *b, const char *text, tok_type type, unsigned meaning)
{
    word *added = &b->rules->words[b->rules->word_count];

    added->length = strlen(text);
    added->text = copy_text(b, text, added->length, b->rules->names_ignore_case);
    if (added->text == NULL)
        return false;
    added->type = type;
    added->meaning = meaning;
    added->order = b->rules->word_count++;
    return true;
}

static bool add_names(builder *b, tok_rule_group group, const tok_words *words, tok_type type,
                      unsigned meaning)
{
    size_t i;

    for (i = 0; i < words->count; i++) {
        if (!is_name(b->rules, words->items[i]))
            return mistake(b, group, i, TOK_RULE_NOT_A_NAME);
        if (!add_word(b, words->items[i], type, meaning))
            return false;
    }
    return true;
}

/* Operators or separators. What looks like a name is compared as one. */
static bool add_symbols(builder *b, tok_rule_group group, const tok_words *words, tok_type type)
{
    literal new_literal = { 0 };
    size_t i;

    new_literal.type = type;
    for (i = 0; i < words->count; i++) {
        const char *text = words->items[i];

        if (!check_mark(b, group, i, text))
            return false;
        if (is_name(b->rules, text)) {
            if (!add_word(b, text, type, 0))
                return false;
        } else if (!add_literal(b, &b->rules->symbols, "", text, b->rules->names_ignore_case,
                                new_literal)) {
            return false;
        }
    }
    return true;
}

static bool is_listed(const tok_words *words, const char *text)
{
    size_t i;

    for (i = 0; i < words->count; i++) {
        if (strcmp(words->items[i], text) == 0)
            return true;
    }
    return false;
}

static bool build_words(builder *b)
{
    const tok_language *l = b->language;
    const tok_regex_rule *regex = &l->regex;
    tok_rules *rules = b->rules;
    size_t symbols = 0, words = 0, i, kept;

    if (!check_words(b, TOK_RULES_OPERATORS, &l->operators) ||
        !check_words(b, TOK_RULES_SEPARATORS, &l->separators) ||
        !check_words(b, TOK_RULES_TYPES, &l->types) ||
        !check_words(b, TOK_RULES_KEYWORDS, &l->keywords) ||
        !check_words(b, TOK_RULES_REGEX, &regex->value_words) ||
        !check_words(b, TOK_RULES_REGEX, &regex->control_words) ||
        !check_words(b, TOK_RULES_REGEX, &regex->block_words))
        return false;
    if (!size_add(&symbols, l->operators.count) || !size_add(&symbols, l->separators.count))
        return no_memory(b);
    words = symbols;
    if (!size_add(&words, l->types.count) || !size_add(&words, l->keywords.count) ||
        !size_add(&words, regex->value_words.count) ||
        !size_add(&words, regex->control_words.count) ||
        !size_add(&words, regex->block_words.count))
        return no_memory(b);
    rules->symbols.items = take_array(b, symbols, sizeof(literal));
    rules->words = take_array(b, words, sizeof(word));
    if (b->status != TOK_OK)
        return false;

    /* Of equal words the first counts, but all their meanings do. The words of
     * the last three groups need not be keywords. */
    if (!add_names(b, TOK_RULES_TYPES, &l->types, TOK_TYPE, 0) ||
        !add_names(b, TOK_RULES_KEYWORDS, &l->keywords, TOK_KEYWORD, 0) ||
        !add_symbols(b, TOK_RULES_OPERATORS, &l->operators, TOK_OPERATOR) ||
        !add_symbols(b, TOK_RULES_SEPARATORS, &l->separators, TOK_SEPARATOR) ||
        !add_names(b, TOK_RULES_REGEX, &regex->value_words, TOK_VARIABLE, WORD_IS_VALUE) ||
        !add_names(b, TOK_RULES_REGEX, &regex->control_words, TOK_VARIABLE, WORD_CONTROLS) ||
        !add_names(b, TOK_RULES_REGEX, &regex->block_words, TOK_VARIABLE, WORD_OPENS_BLOCK))
        return false;
    if (rules->word_count != 0)
        qsort(rules->words, rules->word_count, sizeof *rules->words, compare_words);
    for (i = 1, kept = rules->word_count != 0; i < rules->word_count; i++) {
        word *last = &rules->words[kept - 1], *next = &rules->words[i];

        if (last->length == next->length && memcmp(last->text, next->text, last->length) == 0)
            last->meaning |= next->meaning;
        else
            rules->words[kept++] = *next;
    }
    rules->word_count = kept;
    rules->has_regex = regex->enabled;
    rules->follows_brackets |= regex->enabled;
    return true;
}

/* ---- Patterns ---- */

static bool build_pattern(builder *b, tok_rule_group group, size_t index, const char *text,
                          pattern *out)
{
    if (is_empty(text))
        return mistake(b, group, index, TOK_RULE_EMPTY_ENTRY);
    b->status = pattern_new(&b->rules->allocator, text, b->language->patterns_ignore_case, out,
                            &b->error);
    b->error.group = group;
    b->error.index = index;
    if (b->status != TOK_OK)
        return false;
    if (out->size > b->rules->largest_pattern)
        b->rules->largest_pattern = out->size;
    return true;
}

static void add_first_bytes(tok_rules *rules, const pattern *p, unsigned class)
{
    unsigned c;

    for (c = 0; c < 256; c++) {
        if (byte_set_has(&p->first, (unsigned char)c))
            rules->classes[c] |= (unsigned char)class;
    }
}

static bool build_patterns(builder *b)
{
    const tok_language *l = b->language;
    tok_rules *rules = b->rules;
    size_t i, j;

    if (l->number_count != 0 && l->numbers == NULL)
        return mistake(b, TOK_RULES_NUMBERS, 0, TOK_RULE_MISSING_LIST);
    if (l->pattern_count != 0 && l->patterns == NULL)
        return mistake(b, TOK_RULES_PATTERNS, 0, TOK_RULE_MISSING_LIST);
    if (l->exception_count != 0 && l->exceptions == NULL)
        return mistake(b, TOK_RULES_EXCEPTIONS, 0, TOK_RULE_MISSING_LIST);

    rules->numbers = take_array(b, l->number_count, sizeof *rules->numbers);
    rules->patterns = take_array(b, l->pattern_count, sizeof *rules->patterns);
    rules->exceptions = take_array(b, l->exception_count, sizeof *rules->exceptions);
    if (b->status != TOK_OK)
        return false;

    for (i = 0; i < l->pattern_count; i++) {
        pattern_rule *made = &rules->patterns[i];

        if ((unsigned)l->patterns[i].type >= TOK_TYPE_COUNT)
            return mistake(b, TOK_RULES_PATTERNS, i, TOK_RULE_BAD_TYPE);
        made->type = l->patterns[i].type;
        if (!build_pattern(b, TOK_RULES_PATTERNS, i, l->patterns[i].pattern, &made->pattern))
            return false;
        rules->pattern_count++;
        add_first_bytes(rules, &made->pattern, MAYBE_PATTERN);
    }
    for (i = 0; i < l->number_count; i++) {
        number_rule *made = &rules->numbers[i];

        rules->number_count++; /* from here on tok_rules_free() looks at it */
        if (!build_pattern(b, TOK_RULES_NUMBERS, i, l->numbers[i].pattern, &made->pattern))
            return false;
        made->has_valid = l->numbers[i].valid != NULL;
        if (made->has_valid &&
            !build_pattern(b, TOK_RULES_NUMBERS, i, l->numbers[i].valid, &made->valid))
            return false;
        add_first_bytes(rules, &made->pattern, MAYBE_NUMBER);
    }
    for (i = 0; i < l->exception_count; i++) {
        const tok_exception_rule *e = &l->exceptions[i];

        if (is_empty(e->text))
            return mistake(b, TOK_RULES_EXCEPTIONS, i, TOK_RULE_EMPTY_ENTRY);
        if (is_name(rules, e->text) ||
            (!is_listed(&l->operators, e->text) && !is_listed(&l->separators, e->text)))
            return mistake(b, TOK_RULES_EXCEPTIONS, i, TOK_RULE_NOT_LISTED);
        if (!build_pattern(b, TOK_RULES_EXCEPTIONS, i, e->before, &rules->exceptions[i]))
            return false;
        rules->exception_count++;
        for (j = 0; j < rules->symbols.count; j++) {
            literal *symbol = &rules->symbols.items[j];

            if (symbol->length == strlen(e->text) &&
                texts_match(e->text, symbol->text, symbol->length, symbol->ignore_case))
                symbol->unless = &rules->exceptions[i];
        }
    }
    return true;
}

/* ---- Comments, directives and strings ---- */

static bool build_comments(builder *b)
{
    const tok_language *l = b->language;
    tok_rules *rules = b->rules;
    size_t i;

    if (l->comment_count != 0 && l->comments == NULL)
        return mistake(b, TOK_RULES_COMMENTS, 0, TOK_RULE_MISSING_LIST);
    rules->comments.items = take_array(b, l->comment_count, sizeof(literal));
    rules->comment_rules = take_array(b, l->comment_count, sizeof(tok_comment_rule));
    if (b->status != TOK_OK)
        return false;
    for (i = 0; i < l->comment_count; i++) {
        tok_comment_rule *rule = &rules->comment_rules[i];
        literal added = { 0 };

        *rule = l->comments[i];
        if (!check_mark(b, TOK_RULES_COMMENTS, i, rule->open))
            return false;
        if (rule->close != NULL && rule->close[0] == '\0')
            return mistake(b, TOK_RULES_COMMENTS, i, TOK_RULE_EMPTY_ENTRY);
        added.type = TOK_COMMENT;
        added.rule = rule;
        added.start_only = rule->at_start_only;
        rule->open = copy_text(b, rule->open, strlen(rule->open), l->names_ignore_case);
        if (rule->open == NULL)
            return false;
        if (rule->close != NULL) {
            rule->close = copy_text(b, rule->close, strlen(rule->close), l->names_ignore_case);
            if (rule->close == NULL)
                return false;
        }
        if (!add_literal(b, &rules->comments, "", rule->open, l->names_ignore_case, added))
            return false;
    }
    finish_table(&rules->comments);
    return true;
}

static bool build_directives(builder *b)
{
    const tok_language *l = b->language;
    tok_rules *rules = b->rules;
    size_t i, j;

    if (l->directive_count != 0 && l->directives == NULL)
        return mistake(b, TOK_RULES_DIRECTIVES, 0, TOK_RULE_MISSING_LIST);
    rules->directives.items = take_array(b, l->directive_count, sizeof(literal));
    rules->directive_rules = take_array(b, l->directive_count, sizeof(tok_directive_rule));
    if (b->status != TOK_OK)
        return false;
    for (i = 0; i < l->directive_count; i++) {
        tok_directive_rule *rule = &rules->directive_rules[i];
        const tok_words *words = &l->directives[i].path_words;
        literal added = { 0 };
        const char **copies;

        *rule = l->directives[i];
        if (!check_mark(b, TOK_RULES_DIRECTIVES, i, rule->mark))
            return false;
        if (words->count != 0 && words->items == NULL)
            return mistake(b, TOK_RULES_DIRECTIVES, i, TOK_RULE_MISSING_LIST);
        copies = take_array(b, words->count, sizeof *copies);
        if (copies == NULL)
            return false;
        for (j = 0; j < words->count; j++) {
            if (is_empty(words->items[j]))
                return mistake(b, TOK_RULES_DIRECTIVES, i, TOK_RULE_EMPTY_ENTRY);
            copies[j] = copy_text(b, words->items[j], strlen(words->items[j]), false);
            if (copies[j] == NULL)
                return false;
        }
        rule->path_words.items = copies;
        added.type = TOK_PREPROCESSOR;
        added.rule = rule;
        if (!add_literal(b, &rules->directives, "", rule->mark, l->names_ignore_case, added))
            return false;
    }
    finish_table(&rules->directives);
    return true;
}

static bool build_string(builder *b, size_t index, tok_string_rule *rule)
{
    const tok_language *l = b->language;
    tok_rules *rules = b->rules;
    literal added = { 0 };
    size_t i;

    if (!check_mark(b, TOK_RULES_STRINGS, index, rule->open))
        return false;
    if (is_empty(rule->close))
        return mistake(b, TOK_RULES_STRINGS, index, TOK_RULE_NO_CLOSE);
    if (rule->prefixes.count != 0 && rule->prefixes.items == NULL)
        return mistake(b, TOK_RULES_STRINGS, index, TOK_RULE_MISSING_LIST);
    if (rule->prefix_required && rule->prefixes.count == 0)
        return mistake(b, TOK_RULES_STRINGS, index, TOK_RULE_NO_PREFIX);
    if (rule->code_open != NULL) {
        size_t length = strlen(rule->code_open);

        if (length == 0 || rule->code_open[length - 1] != '{' || !is_listed(&l->separators, "{") ||
            !is_listed(&l->separators, "}"))
            return mistake(b, TOK_RULES_STRINGS, index, TOK_RULE_BAD_CODE_OPEN);
        rules->follows_brackets = true;
        rule->code_open = copy_text(b, rule->code_open, length, l->names_ignore_case);
    }
    added.type = TOK_STRING;
    added.rule = rule;
    rule->close = copy_text(b, rule->close, strlen(rule->close), l->names_ignore_case);
    if (b->status != TOK_OK)
        return false;
    if (!rule->prefix_required &&
        !add_literal(b, &rules->openings, "", rule->open, l->names_ignore_case, added))
        return false;
    for (i = 0; i < rule->prefixes.count; i++) {
        const char *prefix = rule->prefixes.items[i];

        if (!check_mark(b, TOK_RULES_STRINGS, index, prefix))
            return false;
        if (!add_literal(b, &rules->openings, prefix, rule->open,
                         rule->prefix_ignores_case || l->names_ignore_case, added))
            return false;
    }
    /* They point into the caller's table and are not needed any more. */
    rule->open = NULL;
    rule->prefixes = (tok_words){ NULL, 0 };
    return true;
}

static bool build_strings(builder *b)
{
    const tok_language *l = b->language;
    tok_rules *rules = b->rules;
    size_t openings = l->string_count, i;

    if (l->string_count != 0 && l->strings == NULL)
        return mistake(b, TOK_RULES_STRINGS, 0, TOK_RULE_MISSING_LIST);
    for (i = 0; i < l->string_count; i++) {
        if (!size_add(&openings, l->strings[i].prefixes.count))
            return no_memory(b);
    }
    rules->openings.items = take_array(b, openings, sizeof(literal));
    rules->string_rules = take_array(b, l->string_count, sizeof(tok_string_rule));
    if (b->status != TOK_OK)
        return false;
    for (i = 0; i < l->string_count; i++) {
        rules->string_rules[i] = l->strings[i];
        if (!build_string(b, i, &rules->string_rules[i]))
            return false;
    }
    finish_table(&rules->openings);
    return true;
}

/* ---- Public functions ---- */

tok_status tok_rules_new(const tok_language *language, const tok_allocator *allocator,
                         tok_rules **out, tok_rule_error *error)
{
    tok_allocator a = memory_allocator(allocator);
    builder b = { 0 };

    if (out == NULL)
        return TOK_ERR_ARGUMENT;
    *out = NULL;
    if (language == NULL)
        return TOK_ERR_ARGUMENT;

    b.language = language;
    b.rules = memory_resize(&a, NULL, sizeof *b.rules);
    if (b.rules == NULL)
        return TOK_ERR_MEMORY;
    memset(b.rules, 0, sizeof *b.rules);
    b.rules->allocator = a;
    b.rules->names_ignore_case = language->names_ignore_case;
    b.rules->number_then_keyword = language->number_then_keyword;
    b.rules->name_escapes = language->name_escapes;
    b.rules->joins_lines = language->joins_lines;
    b.rules->largest_pattern = 1;

    build_classes(&b);
    if (build_comments(&b) && build_directives(&b) && build_strings(&b) && build_words(&b) &&
        build_patterns(&b)) {
        finish_table(&b.rules->symbols);
        *out = b.rules;
        return TOK_OK;
    }
    if (error != NULL && b.status == TOK_ERR_RULES)
        *error = b.error;
    tok_rules_free(&b.rules);
    return b.status;
}

void tok_rules_free(tok_rules **rules_pointer)
{
    tok_rules *rules = rules_pointer == NULL ? NULL : *rules_pointer;
    arena_block *block, *next;
    tok_allocator a;
    size_t i;

    if (rules == NULL)
        return;
    a = rules->allocator;
    for (i = 0; i < rules->number_count; i++) {
        pattern_free(&a, &rules->numbers[i].pattern);
        pattern_free(&a, &rules->numbers[i].valid);
    }
    for (i = 0; i < rules->pattern_count; i++)
        pattern_free(&a, &rules->patterns[i].pattern);
    for (i = 0; i < rules->exception_count; i++)
        pattern_free(&a, &rules->exceptions[i]);
    for (block = rules->blocks; block != NULL; block = next) {
        next = block->next;
        memory_release(&a, block);
    }
    memory_release(&a, rules);
    *rules_pointer = NULL;
}
