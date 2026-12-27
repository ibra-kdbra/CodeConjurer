/* Patterns: a compiler and a machine that runs all alternatives at once. */
#include "internal.h"

#include <string.h>

enum { MAX_COUNT = 1000, MAX_PROGRAM = 20000, MAX_DEPTH = 100 };

typedef enum operation {
    OP_BYTE,  /* one certain byte */
    OP_SET,   /* one byte of a set */
    OP_SPLIT, /* go on at both targets, the first one is preferred */
    OP_JUMP,  /* go on at the first target */
    OP_END,   /* only at the end of a line */
    OP_MATCH
} operation;

/* Targets are relative, so that code can be moved and copied. */
struct instruction {
    unsigned char operation;
    unsigned char byte;
    int first, second;
};

/* ---- Compiler ---- */

typedef struct compiler {
    const tok_allocator *allocator;
    const char *text;
    size_t at;
    bool ignore_case;
    int depth;
    instruction *code;
    size_t size, capacity;
    byte_set *sets;
    size_t set_count, set_capacity;
    tok_status status;
    tok_rule_reason reason;
    size_t reason_at;
} compiler;

static bool failed(const compiler *c)
{
    return c->status != TOK_OK;
}

static void mistake(compiler *c, tok_rule_reason reason, size_t at)
{
    if (!failed(c)) {
        c->status = TOK_ERR_RULES;
        c->reason = reason;
        c->reason_at = at;
    }
}

/* Opens a hole of one instruction at "at" and fills it. */
static void insert(compiler *c, size_t at, operation op, int first, int second)
{
    instruction *grown;

    if (failed(c))
        return;
    if (c->size >= MAX_PROGRAM) {
        mistake(c, TOK_RULE_TOO_LARGE, c->at);
        return;
    }
    grown = memory_grow(c->allocator, c->code, c->size, &c->capacity, sizeof *grown);
    if (grown == NULL) {
        c->status = TOK_ERR_MEMORY;
        return;
    }
    c->code = grown;
    memmove(c->code + at + 1, c->code + at, (c->size - at) * sizeof *c->code);
    c->code[at] = (instruction){ (unsigned char)op, 0, first, second };
    c->size++;
}

static void append(compiler *c, operation op, int first, int second)
{
    insert(c, c->size, op, first, second);
}

static void append_set(compiler *c, const byte_set *set)
{
    byte_set *grown = memory_grow(c->allocator, c->sets, c->set_count, &c->set_capacity,
                                  sizeof *grown);

    if (grown == NULL) {
        if (!failed(c))
            c->status = TOK_ERR_MEMORY;
        return;
    }
    c->sets = grown;
    c->sets[c->set_count] = *set;
    append(c, OP_SET, (int)c->set_count++, 0);
}

static void append_byte(compiler *c, char byte)
{
    if (c->ignore_case && lower(byte) != byte) {
        byte = lower(byte);
    }
    if (c->ignore_case && byte >= 'a' && byte <= 'z') {
        byte_set both = { { 0 } };

        byte_set_add(&both, (unsigned char)byte);
        byte_set_add(&both, (unsigned char)(byte - 'a' + 'A'));
        append_set(c, &both);
        return;
    }
    append(c, OP_BYTE, 0, 0);
    if (!failed(c))
        c->code[c->size - 1].byte = (unsigned char)byte;
}

static void add_range(byte_set *set, unsigned low, unsigned high)
{
    unsigned b;

    for (b = low; b <= high; b++)
        byte_set_add(set, (unsigned char)b);
}

static void invert(byte_set *set)
{
    size_t i;

    for (i = 0; i < 8; i++)
        set->bits[i] = ~set->bits[i];
}

/* Adds \d, \w, \s or, inverted, \D, \W, \S. False if letter is none of them. */
static bool add_named(byte_set *set, char letter)
{
    byte_set named = { { 0 } };
    size_t i;

    switch (lower(letter)) {
    case 'd':
        add_range(&named, '0', '9');
        break;
    case 'w':
        add_range(&named, '0', '9');
        add_range(&named, 'a', 'z');
        add_range(&named, 'A', 'Z');
        byte_set_add(&named, '_');
        break;
    case 's':
        add_range(&named, '\t', '\r');
        byte_set_add(&named, ' ');
        break;
    default:
        return false;
    }
    if (letter != lower(letter))
        invert(&named);
    for (i = 0; i < 8; i++)
        set->bits[i] |= named.bits[i];
    return true;
}

static int hex_value(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    c = lower(c);
    return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

/* Reads the escape of a single byte; c->at is behind the backslash. */
static char read_escape(compiler *c)
{
    static const char letters[] = "ntrfv", meanings[] = "\n\t\r\f\v";
    size_t start = c->at - 1;
    char e = c->text[c->at];
    const char *found;

    if (e == '\0') {
        mistake(c, TOK_RULE_BAD_ESCAPE, start);
        return 0;
    }
    c->at++;
    found = strchr(letters, e);
    if (found != NULL)
        return meanings[found - letters];
    if (e == 'x') {
        int high = hex_value(c->text[c->at]);
        int low = high < 0 ? -1 : hex_value(c->text[c->at + 1]);

        if (low < 0) {
            mistake(c, TOK_RULE_BAD_ESCAPE, start);
            return 0;
        }
        c->at += 2;
        return (char)(high * 16 + low);
    }
    /* Letters and digits are reserved, everything else stands for itself. */
    if ((lower(e) >= 'a' && lower(e) <= 'z') || (e >= '0' && e <= '9'))
        mistake(c, TOK_RULE_BAD_ESCAPE, start);
    return e;
}

/* One end of a range in [...]. Returns false if a set like \d was added. */
static bool read_member(compiler *c, byte_set *set, char *byte)
{
    if (c->text[c->at] != '\\') {
        *byte = c->text[c->at++];
        return true;
    }
    c->at++;
    if (add_named(set, c->text[c->at])) {
        c->at++;
        return false;
    }
    *byte = read_escape(c);
    return true;
}

/* A class; c->at is behind the "[". */
static void parse_class(compiler *c)
{
    size_t start = c->at - 1;
    byte_set set = { { 0 } };
    bool inverted = c->text[c->at] == '^', first = true;
    unsigned b;

    if (inverted)
        c->at++;
    while (!failed(c) && (c->text[c->at] != ']' || first)) {
        size_t low_at = c->at;
        char low, high;

        first = false;
        if (c->text[c->at] == '\0') {
            mistake(c, TOK_RULE_OPEN_CLASS, start);
            return;
        }
        if (!read_member(c, &set, &low))
            continue;
        high = low;
        if (c->text[c->at] == '-' && c->text[c->at + 1] != ']' && c->text[c->at + 1] != '\0') {
            c->at++;
            if (!read_member(c, &set, &high) || (unsigned char)high < (unsigned char)low) {
                mistake(c, TOK_RULE_BAD_RANGE, low_at);
                return;
            }
        }
        add_range(&set, (unsigned char)low, (unsigned char)high);
    }
    if (failed(c))
        return;
    c->at++;
    for (b = 'a'; c->ignore_case && b <= 'z'; b++) {
        unsigned upper = b - 'a' + 'A';

        if (byte_set_has(&set, (unsigned char)b) || byte_set_has(&set, (unsigned char)upper)) {
            byte_set_add(&set, (unsigned char)b);
            byte_set_add(&set, (unsigned char)upper);
        }
    }
    if (inverted)
        invert(&set);
    append_set(c, &set);
}

/* Reads "{n}", "{n,}" or "{n,m}"; c->at is behind the "{". *most is -1 without
 * an upper limit. */
static void parse_counts(compiler *c, int *least, int *most)
{
    size_t start = c->at - 1;
    int *into = least;
    int digits = 0;

    *least = *most = 0;
    for (;; c->at++) {
        char d = c->text[c->at];

        if (d >= '0' && d <= '9' && *into <= MAX_COUNT) {
            *into = *into * 10 + (d - '0');
            digits++;
        } else if (d == ',' && into == least && digits > 0) {
            into = most;
            digits = 0;
        } else if (d == '}' && (digits > 0 || into == most)) {
            break;
        } else {
            mistake(c, TOK_RULE_BAD_COUNT, start);
            return;
        }
    }
    c->at++;
    if (into == least)
        *most = *least;
    else if (digits == 0)
        *most = -1;
    if (*least > MAX_COUNT || *most > MAX_COUNT || (*most >= 0 && *most < *least))
        mistake(c, TOK_RULE_BAD_COUNT, start);
}

static void split(compiler *c, size_t at, int on, int out, bool lazy)
{
    insert(c, at, OP_SPLIT, lazy ? out : on, lazy ? on : out);
}

/* Repeats the code from start to the end between least and most times. */
static void repeat(compiler *c, size_t start, int least, int most, bool lazy)
{
    size_t length = c->size - start, i;
    size_t copies = (size_t)(most < 0 ? (least > 0 ? least : 1) : most);
    int step = (int)length;
    size_t n;

    if (copies == 0) {
        c->size = start;
        return;
    }
    /* The original is moved behind the code of the copies at the end, so all
     * of them are appended from the first one, which has no split yet. */
    for (n = 1; n < copies && !failed(c); n++) {
        bool optional = most >= 0 && n >= (size_t)least;

        /* Leaving an optional copy leaves all copies after it, too. */
        if (optional)
            append(c, OP_SPLIT, 0, 0);
        for (i = 0; i < length && !failed(c); i++) {
            instruction copy = c->code[start + i];

            append(c, copy.operation, copy.first, copy.second);
            if (!failed(c))
                c->code[c->size - 1].byte = copy.byte;
        }
    }
    if (failed(c))
        return;
    if (most < 0 && least > 0) {
        append(c, OP_SPLIT, lazy ? 1 : -step, lazy ? -step : 1);
    } else if (most < 0) {
        split(c, start, 1, step + 2, lazy);
        append(c, OP_JUMP, -(step + 1), 0);
    } else {
        /* Fill in the splits made above; their targets are the end. */
        size_t split_at = start + (size_t)(least > 0 ? least : 1) * length;

        for (n = (size_t)(least > 0 ? least : 1); n < copies; n++) {
            int out = (int)(c->size - split_at);

            c->code[split_at].first = lazy ? out : 1;
            c->code[split_at].second = lazy ? 1 : out;
            split_at += length + 1;
        }
        if (least == 0)
            split(c, start, 1, (int)(c->size - start) + 1, lazy);
    }
}

static void parse_quantifier(compiler *c, size_t start, bool repeatable)
{
    static const char quantifiers[] = "?*+{";
    char q = c->text[c->at];
    int least, most;
    bool lazy;

    if (q == '\0' || strchr(quantifiers, q) == NULL)
        return;
    if (!repeatable) {
        mistake(c, TOK_RULE_NO_OPERAND, c->at);
        return;
    }
    c->at++;
    least = q == '+' ? 1 : 0;
    most = q == '?' ? 1 : -1;
    if (q == '{')
        parse_counts(c, &least, &most);
    lazy = c->text[c->at] == '?';
    if (lazy)
        c->at++;
    if (failed(c))
        return;
    repeat(c, start, least, most, lazy);
    parse_quantifier(c, start, false); /* "a**" is a mistake */
}

static void parse_alternatives(compiler *c);

static void parse_sequence(compiler *c)
{
    while (!failed(c)) {
        size_t start = c->size, open_at = c->at;
        char ch = c->text[c->at];
        bool repeatable = true;

        switch (ch) {
        case '\0':
        case '|':
        case ')':
            return;
        case '?':
        case '*':
        case '+':
        case '{':
            repeatable = false;
            break;
        case '(':
            c->at++;
            if (++c->depth > MAX_DEPTH) {
                mistake(c, TOK_RULE_TOO_LARGE, open_at);
                return;
            }
            parse_alternatives(c);
            c->depth--;
            if (!failed(c) && c->text[c->at] != ')')
                mistake(c, TOK_RULE_OPEN_GROUP, open_at);
            c->at++;
            break;
        case '[':
            c->at++;
            parse_class(c);
            break;
        case '.': {
            byte_set all = { { (1u << '\n') | (1u << '\r') } };

            c->at++;
            invert(&all);
            append_set(c, &all);
            break;
        }
        case '$':
            c->at++;
            append(c, OP_END, 0, 0);
            repeatable = false;
            break;
        case '\\': {
            byte_set named = { { 0 } };

            c->at++;
            if (add_named(&named, c->text[c->at])) {
                c->at++;
                append_set(c, &named);
            } else {
                append_byte(c, read_escape(c));
            }
            break;
        }
        default:
            c->at++;
            append_byte(c, ch);
            break;
        }
        if (!failed(c))
            parse_quantifier(c, start, repeatable);
    }
}

static void parse_alternatives(compiler *c)
{
    size_t last_jump = NONE;

    for (;;) {
        size_t start = c->size, previous;

        parse_sequence(c);
        if (failed(c))
            return;
        if (c->text[c->at] != '|')
            break;
        c->at++;
        insert(c, start, OP_SPLIT, 1, (int)(c->size - start) + 2);
        append(c, OP_JUMP, 0, 0);
        if (failed(c))
            return;
        /* The jumps to the end are linked until the end is known. */
        previous = last_jump == NONE ? 0 : c->size - 1 - last_jump;
        last_jump = c->size - 1;
        c->code[last_jump].second = (int)previous;
    }
    while (last_jump != NONE) {
        size_t distance = (size_t)c->code[last_jump].second;

        c->code[last_jump].first = (int)(c->size - last_jump);
        c->code[last_jump].second = 0;
        last_jump = distance == 0 ? NONE : last_jump - distance;
    }
}

/* ---- Machine ---- */

/*
 * The memory of a machine for programs of n instructions: two lists of
 * threads, a stack for following jumps, and for each instruction the step in
 * which it was last visited.
 */
typedef struct threads {
    const pattern *pattern;
    uint32_t *stack, *visited;
    uint32_t step;
} threads;

bool machine_new(const tok_allocator *a, size_t capacity, machine *m)
{
    size_t size = 0;

    m->capacity = capacity;
    m->memory = NULL;
    if (size_add_product(&size, capacity, 5 * sizeof *m->memory))
        m->memory = memory_resize(a, NULL, size);
    return m->memory != NULL;
}

void machine_free(const tok_allocator *a, machine *m)
{
    memory_release(a, m->memory);
    m->memory = NULL;
}

static bool line_ends(const char *text, size_t size, size_t at)
{
    return at == size || text[at] == '\n' || text[at] == '\r';
}

/* Adds the threads that wait for a byte, starting from instruction pc. */
static size_t add_threads(threads *t, uint32_t *list, size_t count, uint32_t pc, bool at_end)
{
    size_t depth = 0;

    t->stack[depth++] = pc;
    while (depth > 0) {
        const instruction *i;

        pc = t->stack[--depth];
        if (t->visited[pc] == t->step)
            continue;
        t->visited[pc] = t->step;
        i = &t->pattern->code[pc];
        switch (i->operation) {
        case OP_SPLIT: /* the preferred way is on top of the stack */
            t->stack[depth++] = (uint32_t)((int)pc + i->second);
            t->stack[depth++] = (uint32_t)((int)pc + i->first);
            break;
        case OP_JUMP:
            t->stack[depth++] = (uint32_t)((int)pc + i->first);
            break;
        case OP_END:
            if (at_end)
                t->stack[depth++] = pc + 1;
            break;
        default:
            list[count++] = pc;
            break;
        }
    }
    return count;
}

static size_t run(const pattern *p, machine *m, const char *text, size_t size, size_t at,
                  bool whole)
{
    /* A visited instruction pushes at most two more, so the stack never holds
     * more than twice the size of the program. */
    uint32_t *now = m->memory, *next = now + m->capacity;
    threads t = { p, m->memory + 2 * m->capacity, m->memory + 4 * m->capacity, 0 };
    size_t count, best = NONE, start = at;

    /* 0xff...: no step has this number before it wraps around. */
    memset(t.visited, 0xff, p->size * sizeof *t.visited);
    count = add_threads(&t, now, 0, 0, line_ends(text, size, at));
    while (count > 0) {
        size_t next_count = 0, i;
        uint32_t *swap;

        if (++t.step == UINT32_MAX) {
            memset(t.visited, 0xff, p->size * sizeof *t.visited);
            t.step = 0;
        }
        for (i = 0; i < count; i++) {
            const instruction *in = &p->code[now[i]];

            if (in->operation == OP_MATCH) {
                if (whole && at != size)
                    continue;
                best = at - start;
                break; /* the threads behind this one are less preferred */
            }
            if (at < size && (in->operation == OP_BYTE
                                  ? in->byte == (unsigned char)text[at]
                                  : byte_set_has(&p->sets[in->first], (unsigned char)text[at])))
                next_count = add_threads(&t, next, next_count, now[i] + 1,
                                         line_ends(text, size, at + 1));
        }
        swap = now;
        now = next;
        next = swap;
        count = next_count;
        at++;
    }
    return best;
}

size_t pattern_match(const pattern *p, machine *m, const char *text, size_t size, size_t at)
{
    return run(p, m, text, size, at, false);
}

bool pattern_match_all(const pattern *p, machine *m, const char *text, size_t size)
{
    return run(p, m, text, size, 0, true) == size;
}

/* ---- Putting it together ---- */

/* Finds the bytes a match can start with. False if none is needed. */
static bool find_first(pattern *p, machine *m)
{
    threads t = { p, m->memory + 2 * m->capacity, m->memory + 4 * m->capacity, 0 };
    size_t count, i, j;

    memset(t.visited, 0xff, p->size * sizeof *t.visited);
    /* Whether a line ends is not known here, so assume it. */
    count = add_threads(&t, m->memory, 0, 0, true);
    for (i = 0; i < count; i++) {
        const instruction *in = &p->code[m->memory[i]];

        if (in->operation == OP_MATCH)
            return false;
        if (in->operation == OP_BYTE)
            byte_set_add(&p->first, in->byte);
        for (j = 0; in->operation == OP_SET && j < 8; j++)
            p->first.bits[j] |= p->sets[in->first].bits[j];
    }
    return true;
}

void pattern_free(const tok_allocator *a, pattern *p)
{
    memory_release(a, p->code);
    memory_release(a, p->sets);
    memset(p, 0, sizeof *p);
}

tok_status pattern_new(const tok_allocator *a, const char *text, bool ignore_case, pattern *out,
                       tok_rule_error *error)
{
    compiler c = { 0 };
    machine m = { NULL, 0 };

    memset(out, 0, sizeof *out);
    c.allocator = a;
    c.text = text;
    c.ignore_case = ignore_case;
    parse_alternatives(&c);
    if (!failed(&c) && c.text[c.at] == ')')
        mistake(&c, TOK_RULE_CLOSED_GROUP, c.at);
    append(&c, OP_MATCH, 0, 0);
    out->code = c.code;
    out->size = c.size;
    out->sets = c.sets;
    out->set_count = c.set_count;

    if (!failed(&c) && !machine_new(a, out->size, &m))
        c.status = TOK_ERR_MEMORY;
    if (!failed(&c) && !find_first(out, &m))
        mistake(&c, TOK_RULE_MATCHES_EMPTY, 0);
    machine_free(a, &m);
    if (failed(&c)) {
        pattern_free(a, out);
        error->reason = c.reason;
        error->position = c.reason_at;
        error->in_pattern = c.status == TOK_ERR_RULES;
    }
    return c.status;
}
