#include "syntax.h"

#include "mem.h"
#include "utf8.h"
#include "words.h"

#include <string.h>

/* ---- languages ---------------------------------------------------------------------------- */

static const struct language languages[LANG_COUNT] = {
    [LANG_C] = {"c", "C", ".c .h", false, false},
    [LANG_CPP] = {"c++", "C++", ".cpp .cc .cxx .hpp .hh .hxx", false, false},
    [LANG_CSHARP] = {"csharp", "C#", ".cs", false, false},
    [LANG_JAVA] = {"java", "Java", ".java", false, false},
    [LANG_JS] = {"javascript", "JavaScript", ".js .mjs .cjs", false, false},
    [LANG_JSON] = {"json", "JSON", ".json", false, false},
    [LANG_MAKE] = {"make", "Makefile", "Makefile makefile GNUmakefile .mk", false, false},
    [LANG_MARKDOWN] = {"markdown", "Markdown", ".md .markdown", false, true},
    [LANG_PYTHON] = {"python", "Python", ".py", false, false},
    [LANG_SHELL] = {"shell", "Shell", ".sh .bash", false, false},
    [LANG_SQL] = {"sql", "SQL", ".sql", true, false},
    [LANG_TS] = {"typescript", "TypeScript", ".ts .mts .cts", false, false},
};

const struct language *language_list(size_t *count)
{
    *count = LANG_COUNT;
    return languages;
}

const struct language *language_by_name(const char *name)
{
    size_t i;

    for (i = 0; i < LANG_COUNT; i++)
        if (strcmp(languages[i].name, name) == 0)
            return &languages[i];
    return NULL;
}

static char lower(char c)
{
    return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c;
}

static bool same(const char *a, const char *b, size_t n, bool any_case)
{
    size_t i;

    for (i = 0; i < n; i++)
        if (any_case ? lower(a[i]) != lower(b[i]) : a[i] != b[i])
            return false;
    return true;
}

/* Is `word` one of the words in a list separated by blanks? */
static bool listed(const char *list, const char *word, size_t n, bool any_case)
{
    while (*list) {
        size_t len = strcspn(list, " ");
        if (len == n && same(list, word, n, any_case))
            return true;
        list += len;
        list += *list == ' ';
    }
    return false;
}

static bool contains(const char *s, size_t n, const char *what)
{
    size_t len = strlen(what), i;

    for (i = 0; i + len <= n; i++)
        if (memcmp(s + i, what, len) == 0)
            return true;
    return false;
}

const struct language *language_detect(const char *path, const char *line, size_t n)
{
    size_t i;

    if (path) {
        const char *base = strrchr(path, '/'), *dot;
        base = base ? base + 1 : path;
        dot = strrchr(base, '.');
        for (i = 0; i < LANG_COUNT; i++) {
            const struct language *l = &languages[i];
            if (listed(l->patterns, base, strlen(base), l->any_case) ||
                (dot && dot != base && listed(l->patterns, dot, strlen(dot), l->any_case)))
                return l;
        }
    }
    if (n > 2 && line[0] == '#' && line[1] == '!') {
        if (n > 256)
            n = 256;
        if (contains(line, n, "python"))
            return &languages[LANG_PYTHON];
        if (contains(line, n, "node"))
            return &languages[LANG_JS];
        if (contains(line, n, "/sh") || contains(line, n, "bash") || contains(line, n, " sh"))
            return &languages[LANG_SHELL];
    }
    return NULL;
}

/* ---- words -------------------------------------------------------------------------------- */

static uint32_t hash_bytes(const char *s, size_t n, bool any_case)
{
    uint32_t h = 2166136261u;
    size_t i;

    for (i = 0; i < n; i++)
        h = (h ^ (unsigned char)(any_case ? lower(s[i]) : s[i])) * 16777619u;
    return h;
}

static bool load_words(struct syntax *s, const struct word_group *g)
{
    s->word_room = 2048;
    s->words = mem_alloc(s->word_room * sizeof *s->words);
    if (!s->words)
        return false;
    memset(s->words, 0, s->word_room * sizeof *s->words);
    for (; g->words; g++) {
        const char *p = g->words;
        while (*p) {
            size_t len = strcspn(p, " ");
            if (len) {
                size_t i = hash_bytes(p, len, false) & (s->word_room - 1);
                while (s->words[i].s)
                    i = (i + 1) & (s->word_room - 1);
                s->words[i] = (struct word){p, (uint32_t)len, g->face};
            }
            p += len;
            p += *p == ' ';
        }
    }
    return true;
}

static uint8_t face_of_word(const struct syntax *s, const char *w, size_t n)
{
    bool any_case = s->lang->any_case;
    size_t i = hash_bytes(w, n, any_case) & (s->word_room - 1);

    for (; s->words[i].s; i = (i + 1) & (s->word_room - 1))
        if (s->words[i].len == n && same(s->words[i].s, w, n, any_case))
            return s->words[i].face;
    return FACE_TEXT;
}

/* ---- states ------------------------------------------------------------------------------- */

enum mode {
    IN_CODE,
    IN_COMMENT,      /* between the marks of a block comment */
    IN_LINE_COMMENT, /* continued by a backslash */
    IN_STRING,       /* `quote` ends it */
    IN_LONG_STRING,  /* three times `quote` ends it */
    IN_RAW,          /* `end` ends it, nothing is special inside */
    IN_VERBATIM,     /* `quote` ends it unless it is doubled */
    IN_TEMPLATE,     /* text of a template literal */
    IN_INCLUDE,      /* a header name follows */
    IN_MESSAGE,      /* free text of #error */
    IN_HERE          /* until a line that is `end` */
};

#define END_MAX 64
#define NEST_MAX 16

/* A state is zero everywhere at the start of a text. */
struct state {
    uint8_t mode;
    uint8_t quote;
    uint8_t flag;  /* depends on the language and the mode */
    uint8_t nest;  /* template literals around the place */
    uint8_t end_len;
    char end[END_MAX];
    uint32_t braces[NEST_MAX]; /* open ones in the ${ } of each of these templates */
};

#define STATE_HEAD 5

static uint32_t state_number(struct syntax *s, const struct state *st)
{
    char key[STATE_HEAD + sizeof st->end + sizeof st->braces];
    size_t n = STATE_HEAD, i, room;
    uint32_t hash;

    key[0] = (char)st->mode;
    key[1] = (char)st->quote;
    key[2] = (char)st->flag;
    key[3] = (char)st->nest;
    key[4] = (char)st->end_len;
    memcpy(key + n, st->end, st->end_len);
    n += st->end_len;
    memcpy(key + n, st->braces, st->nest * sizeof *st->braces);
    n += st->nest * sizeof *st->braces;
    if (n == STATE_HEAD && !st->mode && !st->quote && !st->flag)
        return 0;

    hash = hash_bytes(key, n, false);
    if (s->state_count * 2 >= s->slot_room) {
        struct state_slot *fresh;
        room = s->slot_room ? s->slot_room * 2 : 64;
        fresh = mem_alloc(room * sizeof *fresh);
        if (!fresh)
            return UINT32_MAX;
        memset(fresh, 0, room * sizeof *fresh);
        for (i = 0; i < s->slot_room; i++) {
            size_t k = s->slots[i].hash & (room - 1);
            if (!s->slots[i].id)
                continue;
            while (fresh[k].id)
                k = (k + 1) & (room - 1);
            fresh[k] = s->slots[i];
        }
        mem_free(s->slots);
        s->slots = fresh;
        s->slot_room = room;
    }
    for (i = hash & (s->slot_room - 1); s->slots[i].id; i = (i + 1) & (s->slot_room - 1))
        if (s->slots[i].hash == hash && s->slots[i].len == n &&
            memcmp(s->states + s->slots[i].at, key, n) == 0)
            return s->slots[i].id;
    if (s->states_len + n >= UINT32_MAX || s->state_count + 1 >= UINT32_MAX - 1 ||
        !mem_reserve(&s->states, &s->states_room, s->states_len + n, 1) ||
        !mem_reserve(&s->state_at, &s->state_room, s->state_count + 1, sizeof *s->state_at))
        return UINT32_MAX;
    memcpy(s->states + s->states_len, key, n);
    s->state_at[s->state_count] = (uint32_t)s->states_len;
    s->slots[i] = (struct state_slot){hash, (uint32_t)s->states_len, (uint32_t)n,
                                      (uint32_t)++s->state_count};
    s->states_len += n;
    return s->slots[i].id;
}

static struct state state_of(const struct syntax *s, uint32_t number)
{
    struct state st;
    const char *key;

    memset(&st, 0, sizeof st);
    if (number == 0 || number > s->state_count)
        return st;
    key = s->states + s->state_at[number - 1];
    st.mode = (uint8_t)key[0];
    st.quote = (uint8_t)key[1];
    st.flag = (uint8_t)key[2];
    st.nest = (uint8_t)key[3];
    st.end_len = (uint8_t)key[4];
    memcpy(st.end, key + STATE_HEAD, st.end_len);
    memcpy(st.braces, key + STATE_HEAD + st.end_len, st.nest * sizeof *st.braces);
    return st;
}

/* ---- parts that several languages share --------------------------------------------------- */

struct lexer {
    const struct syntax *syntax;
    const char *s;
    size_t n, i;
    uint8_t *faces;
    struct state st;
    int misses; /* searches for an end that is not in the line, see find_end() */
};

/* A line with thousands of opening marks and no closing one would be searched again and again. */
#define MISS_LIMIT 16

static void paint(struct lexer *x, size_t from, size_t to, enum face face)
{
    if (x->faces && to > from)
        memset(x->faces + from, face, to - from);
}

static bool is_digit(char c)
{
    return c >= '0' && c <= '9';
}

static bool is_hex(char c)
{
    return is_digit(c) || (lower(c) >= 'a' && lower(c) <= 'f');
}

static bool is_blank(char c)
{
    return c == ' ' || c == '\t' || c == '\f' || c == '\v';
}

/* Like strchr(), but a NUL byte of the text is in no set. */
static bool one_of(const char *set, char c)
{
    return c != '\0' && strchr(set, c) != NULL;
}

static char at(const struct lexer *x, size_t i)
{
    return i < x->n ? x->s[i] : '\0';
}

static bool looking_at(const struct lexer *x, size_t i, const char *what)
{
    size_t n = strlen(what);

    return i <= x->n && x->n - i >= n && memcmp(x->s + i, what, n) == 0;
}

static size_t skip_blanks(const struct lexer *x, size_t i)
{
    while (i < x->n && is_blank(x->s[i]))
        i++;
    return i;
}

/* End of the word that starts at `i`; `i` itself if none does. Digits count as part of it. */
static size_t word_end(const struct lexer *x, size_t i)
{
    while (i < x->n) {
        unsigned char c = (unsigned char)x->s[i];
        uint32_t cp;
        size_t len = 1;
        if (c >= 0x80) {
            len = utf8_decode(x->s + i, x->n - i, &cp);
            if (len == 0 || !(cp_is_word(cp) || cp_width(cp) == 0))
                break;
        } else if (!cp_is_word(c) && c != '$') {
            break;
        }
        i += len;
    }
    return i;
}

/* Length of the escape sequence at the backslash in `i`. */
static size_t escape_length(const struct lexer *x, size_t i)
{
    size_t k = i + 2, max = 0;
    char c = at(x, i + 1);
    uint32_t cp;

    if (i + 1 >= x->n)
        return 1;
    if (c == 'x')
        max = 2;
    else if (c == 'u')
        max = 4;
    else if (c == 'U')
        max = 8;
    if (max) {
        if (at(x, k) == '{') {
            for (k++; is_hex(at(x, k)); k++)
                ;
            return at(x, k) == '}' ? k + 1 - i : 2;
        }
        while (max-- && is_hex(at(x, k)))
            k++;
        return k - i;
    }
    if (c >= '0' && c <= '7') {
        for (max = 2; max && at(x, k) >= '0' && at(x, k) <= '7'; max--)
            k++;
        return k - i;
    }
    max = utf8_decode(x->s + i + 1, x->n - i - 1, &cp);
    return 1 + (max ? max : 1);
}

/* Text up to the closing `quote`, from the current place. True if the quote is in this line. */
static bool string_rest(struct lexer *x, char quote, int count, bool escapes)
{
    while (x->i < x->n) {
        size_t from = x->i;
        if (x->s[x->i] == '\\') {
            size_t len = escape_length(x, x->i);
            x->i += len;
            paint(x, from, x->i, escapes ? FACE_ESCAPE : FACE_STRING);
        } else if (x->s[x->i] == quote &&
                   (count == 1 || (at(x, x->i + 1) == quote && at(x, x->i + 2) == quote))) {
            x->i += (size_t)count;
            paint(x, from, x->i, FACE_STRING);
            return true;
        } else {
            paint(x, x->i, x->i + 1, FACE_STRING);
            x->i++;
        }
    }
    return false;
}

/* Does the line end with a backslash that is not escaped itself? */
static bool ends_with_backslash(const struct lexer *x)
{
    size_t k = x->n;

    while (k > 0 && x->s[k - 1] == '\\')
        k--;
    return (x->n - k) & 1;
}

/* A string of one line that a backslash may continue. */
static void short_string(struct lexer *x, char quote, bool escapes)
{
    bool open = !string_rest(x, quote, 1, escapes) && ends_with_backslash(x);

    x->st.mode = open ? IN_STRING : IN_CODE;
    x->st.quote = open ? (uint8_t)quote : 0;
    if (open)
        x->st.flag = !escapes;
}

/* Everything up to and with `end`; the mode stays when it is not in this line. */
static bool until(struct lexer *x, const char *end, size_t len, enum face face)
{
    size_t from = x->i, k;

    for (k = x->i; k + len <= x->n; k++)
        if (x->s[k] == end[0] && memcmp(x->s + k, end, len) == 0) {
            x->i = k + len;
            paint(x, from, x->i, face);
            return true;
        }
    x->i = x->n;
    paint(x, from, x->n, face);
    return false;
}

static void comment_rest(struct lexer *x)
{
    if (until(x, "*/", 2, FACE_COMMENT))
        x->st.mode = IN_CODE;
}

static void comment_start(struct lexer *x)
{
    paint(x, x->i, x->i + 2, FACE_COMMENT);
    x->i += 2;
    x->st.mode = IN_COMMENT;
    comment_rest(x);
}

/* A string in which only the doubled quote is special, over any number of lines. */
static void verbatim_rest(struct lexer *x, char quote, enum face face)
{
    size_t from = x->i;

    while (x->i < x->n) {
        if (x->s[x->i++] != quote)
            continue;
        if (at(x, x->i) == quote) {
            x->i++;
            continue;
        }
        x->st.mode = IN_CODE;
        x->st.quote = 0;
        paint(x, from, x->i, face);
        return;
    }
    x->st.mode = IN_VERBATIM;
    x->st.quote = (uint8_t)quote;
    paint(x, from, x->i, face);
}

static bool starts_number(const struct lexer *x)
{
    return is_digit(at(x, x->i)) || (at(x, x->i) == '.' && is_digit(at(x, x->i + 1)));
}

/* The digits of a number after a prefix such as 0x, with separators and a suffix. */
static size_t alnum_end(const struct lexer *x, size_t i)
{
    while (i < x->n && (cp_is_word((unsigned char)x->s[i]) && (unsigned char)x->s[i] < 0x80))
        i++;
    return i;
}

static size_t digits_end(const struct lexer *x, size_t i)
{
    while (is_digit(at(x, i)) || (at(x, i) == '_' && is_digit(at(x, i + 1))))
        i++;
    return i;
}

/* Exponent and suffix behind the digits: 1e-3, 10n, 2j, 1.5f, 3UL. */
static size_t number_end(const struct lexer *x, size_t i)
{
    size_t k = i + 1;

    if (lower(at(x, i)) == 'e') {
        if (at(x, k) == '+' || at(x, k) == '-')
            k++;
        if (is_digit(at(x, k)))
            i = digits_end(x, k);
    }
    for (k = i; k < i + 3 && one_of("nNjJfFdDlLmMuU", at(x, k)); k++)
        ;
    return word_end(x, k) == k ? k : i;
}

/* Number of Python, JavaScript, Java, C#, SQL and JSON. */
static void plain_number(struct lexer *x)
{
    size_t from = x->i, i = x->i, k;
    char next = lower(at(x, i + 1));

    if (x->s[i] == '0' && (next == 'x' || next == 'b' || next == 'o') &&
        (is_hex(at(x, i + 2)) || at(x, i + 2) == '_')) {
        x->i = alnum_end(x, i + 2);
        paint(x, from, x->i, FACE_NUMBER);
        return;
    }
    i = digits_end(x, i);
    if (at(x, i) == '.' && at(x, i + 1) != '.') {
        k = number_end(x, digits_end(x, i + 1));
        /* In 1.real the point belongs to the name. */
        if (is_digit(at(x, i + 1)) || word_end(x, k) == k) {
            x->i = k;
            paint(x, from, k, FACE_NUMBER);
            return;
        }
    }
    x->i = number_end(x, i);
    paint(x, from, x->i, FACE_NUMBER);
}

/* Number of C and C++, which the standards call a preprocessing number. */
static void c_number(struct lexer *x)
{
    size_t from = x->i;

    while (x->i < x->n) {
        char c = x->s[x->i], next = at(x, x->i + 1);
        if ((c == 'e' || c == 'E' || c == 'p' || c == 'P') && (next == '+' || next == '-') &&
            !(lower(c) == 'e' && at(x, from) == '0' && lower(at(x, from + 1)) == 'x'))
            x->i += 2;
        else if (c == '.' || ((unsigned char)c < 0x80 && cp_is_word((unsigned char)c)))
            x->i++;
        else if (c == '\'' && (unsigned char)next < 0x80 && cp_is_word((unsigned char)next))
            x->i += 2;
        else
            break;
    }
    paint(x, from, x->i, FACE_NUMBER);
}

/* ---- C, C++, C#, Java, JavaScript, TypeScript --------------------------------------------- */

static bool is_c(const struct lexer *x)
{
    return x->syntax->dialect == LANG_C || x->syntax->dialect == LANG_CPP;
}

static bool is_js(const struct lexer *x)
{
    return x->syntax->dialect == LANG_JS || x->syntax->dialect == LANG_TS;
}

static void line_comment(struct lexer *x)
{
    paint(x, x->i, x->n, FACE_COMMENT);
    x->i = x->n;
    x->st.mode = is_c(x) && ends_with_backslash(x) ? IN_LINE_COMMENT : IN_CODE;
}

static void message_rest(struct lexer *x)
{
    x->i = x->n;
    x->st.mode = is_c(x) && ends_with_backslash(x) ? IN_MESSAGE : IN_CODE;
}

static void header_name(struct lexer *x)
{
    size_t from = skip_blanks(x, x->i), k;
    char close = at(x, from) == '<' ? '>' : at(x, from) == '"' ? '"' : '\0';

    x->st.mode = IN_CODE;
    x->i = from;
    if (at(x, from) == '\\' && from + 1 == x->n) {
        x->st.mode = IN_INCLUDE;
        x->i = x->n;
    } else if (close) {
        for (k = from + 1; k < x->n && x->s[k] != close; k++)
            ;
        if (k < x->n) {
            x->i = k + 1;
            paint(x, from, x->i, FACE_HEADER);
        }
    }
}

static void directive(struct lexer *x)
{
    size_t from = x->i, word = skip_blanks(x, x->i + 1), end = word_end(x, word);
    size_t len = end - word;

    paint(x, from, end > word ? end : from + 1, FACE_PREPROCESSOR);
    x->i = end > word ? end : from + 1;
    if (is_c(x) && listed("include include_next import embed", x->s + word, len, false))
        header_name(x);
    else if (listed("error warning region endregion", x->s + word, len, false))
        message_rest(x);
}

/* R"end( ... )end" */
static bool raw_string(struct lexer *x, size_t from, size_t quote)
{
    size_t k = quote + 1;

    while (k < x->n && k - quote <= 17 && !one_of(" ()\\\t\"", x->s[k]))
        k++;
    if (at(x, k) != '(' || k - quote > 17)
        return false;
    x->st.mode = IN_RAW;
    x->st.end[0] = ')';
    memcpy(x->st.end + 1, x->s + quote + 1, k - quote - 1);
    x->st.end_len = (uint8_t)(k - quote + 1);
    x->st.end[x->st.end_len - 1] = '"';
    paint(x, from, k + 1, FACE_STRING);
    x->i = k + 1;
    return true;
}

static void raw_rest(struct lexer *x)
{
    if (until(x, x->st.end, x->st.end_len, FACE_STRING)) {
        x->st.mode = IN_CODE;
        x->st.end_len = 0;
        memset(x->st.end, 0, sizeof x->st.end);
    }
}

/* A string with an optional prefix at `from`; `quote` is the place of the opening mark. */
static void string_start(struct lexer *x, size_t from, size_t quote)
{
    int d = x->syntax->dialect;
    char q = x->s[quote];
    bool three = q == '"' && at(x, quote + 1) == '"' && at(x, quote + 2) == '"';

    if (d == LANG_CPP && quote > from && x->s[quote - 1] == 'R' && raw_string(x, from, quote)) {
        raw_rest(x);
        return;
    }
    if (d == LANG_CSHARP && q == '"' && quote > from && memchr(x->s + from, '@', quote - from)) {
        paint(x, from, quote + 1, FACE_STRING);
        x->i = quote + 1;
        verbatim_rest(x, '"', FACE_STRING);
        return;
    }
    if (d == LANG_CSHARP && three) {
        size_t k = quote;
        while (at(x, k) == '"' && k - quote < END_MAX)
            k++;
        x->st.mode = IN_RAW;
        x->st.end_len = (uint8_t)(k - quote);
        memset(x->st.end, '"', k - quote);
        paint(x, from, k, FACE_STRING);
        x->i = k;
        raw_rest(x);
        return;
    }
    if (d == LANG_JAVA && three) {
        paint(x, from, quote + 3, FACE_STRING);
        x->i = quote + 3;
        x->st.mode = IN_LONG_STRING;
        x->st.quote = '"';
        if (string_rest(x, '"', 3, true)) {
            x->st.mode = IN_CODE;
            x->st.quote = 0;
        }
        return;
    }
    paint(x, from, quote + 1, FACE_STRING);
    x->i = quote + 1;
    short_string(x, q, true);
    if (x->st.mode == IN_STRING && !is_c(x) && !is_js(x)) {
        x->st.mode = IN_CODE;
        x->st.quote = 0;
    }
}

static bool regular_expression(struct lexer *x)
{
    size_t k = x->i + 1;
    bool set = false;

    if (x->misses >= MISS_LIMIT)
        return false;
    for (; k < x->n; k++) {
        char c = x->s[k];
        if (c == '\\')
            k++;
        else if (c == '[')
            set = true;
        else if (c == ']')
            set = false;
        else if (c == '/' && !set)
            break;
    }
    if (k >= x->n) {
        x->misses++;
        return false;
    }
    k = word_end(x, k + 1);
    paint(x, x->i, k, FACE_STRING);
    x->i = k;
    return true;
}

static void template_rest(struct lexer *x)
{
    x->st.mode = IN_TEMPLATE;
    while (x->i < x->n) {
        size_t from = x->i;
        if (x->s[x->i] == '\\') {
            x->i += escape_length(x, x->i);
            paint(x, from, x->i, FACE_ESCAPE);
        } else if (x->s[x->i] == '`') {
            x->i++;
            paint(x, from, x->i, FACE_STRING);
            x->st.mode = IN_CODE;
            x->st.flag = 1;
            return;
        } else if (looking_at(x, x->i, "${") && x->st.nest < NEST_MAX) {
            x->i += 2;
            paint(x, from, x->i, FACE_ESCAPE);
            x->st.braces[x->st.nest++] = 0;
            x->st.mode = IN_CODE;
            x->st.flag = 0;
            return;
        } else {
            x->i++;
            paint(x, from, x->i, FACE_STRING);
        }
    }
}

static bool is_prefix(const struct lexer *x, const char *w, size_t n, char quote)
{
    if (x->syntax->dialect == LANG_C)
        return listed("L u U u8", w, n, false);
    if (x->syntax->dialect == LANG_CPP)
        return listed(quote == '"' ? "L u U u8 R LR uR UR u8R" : "L u U u8", w, n, false);
    return false;
}

static void c_like(struct lexer *x)
{
    int d = x->syntax->dialect;
    bool first = !(is_c(x) && x->st.flag); /* nothing but blanks so far in this line */
    bool dot = false;                      /* the name of a member follows */

    if (is_c(x) && x->st.mode != IN_STRING)
        x->st.flag = 0;
    /* What the line before left open. */
    switch (x->st.mode) {
    case IN_LINE_COMMENT: line_comment(x); break;
    case IN_MESSAGE: message_rest(x); break;
    case IN_INCLUDE: header_name(x); first = false; break;
    case IN_STRING:
        short_string(x, (char)x->st.quote, true);
        x->st.flag = is_js(x) && x->st.mode == IN_CODE;
        first = false;
        break;
    case IN_CODE:
        if (is_js(x) && looking_at(x, 0, "#!"))
            line_comment(x);
        break;
    case IN_RAW: raw_rest(x); first = false; break;
    case IN_VERBATIM: verbatim_rest(x, (char)x->st.quote, FACE_STRING); break;
    case IN_LONG_STRING:
        if (string_rest(x, (char)x->st.quote, 3, true)) {
            x->st.mode = IN_CODE;
            x->st.quote = 0;
        }
        break;
    default: break;
    }
    while (x->i < x->n) {
        char c = x->s[x->i], next = at(x, x->i + 1);
        size_t end;

        if (x->st.mode == IN_COMMENT) {
            comment_rest(x);
            continue;
        }
        if (x->st.mode == IN_TEMPLATE) {
            template_rest(x);
            continue;
        }
        if (is_blank(c)) {
            x->i++;
            continue;
        }
        if (c == '/' && next == '/') {
            line_comment(x);
            break;
        }
        if (c == '/' && next == '*') {
            comment_start(x);
            continue;
        }
        if (first && c == '#' && (is_c(x) || d == LANG_CSHARP)) {
            directive(x);
            first = false;
            continue;
        }
        first = false;
        if (starts_number(x) && !(c == '.' && dot)) {
            if (is_c(x))
                c_number(x);
            else
                plain_number(x);
            dot = false;
            x->st.flag = is_js(x);
            continue;
        }
        if (d == LANG_CSHARP && (c == '@' || c == '$')) {
            for (end = x->i; at(x, end) == '@' || at(x, end) == '$'; end++)
                ;
            if (at(x, end) == '"') {
                string_start(x, x->i, end);
                continue;
            }
            x->i = end; /* @class is a name */
            dot = true;
            continue;
        }
        end = word_end(x, x->i);
        if (end > x->i) {
            const char *w = x->s + x->i;
            size_t len = end - x->i;
            enum face face;
            if (d == LANG_JAVA && looking_at(x, x->i, "non-sealed") &&
                word_end(x, x->i + 10) == x->i + 10)
                end = x->i + (len = 10);
            if ((at(x, end) == '"' || at(x, end) == '\'') && is_prefix(x, w, len, at(x, end))) {
                string_start(x, x->i, end);
                dot = false;
                continue;
            }
            face = dot && !is_c(x) ? FACE_TEXT : (enum face)face_of_word(x->syntax, w, len);
            paint(x, x->i, end, face);
            if (is_js(x))
                x->st.flag = !(face == FACE_KEYWORD &&
                               listed("await case delete do else extends in instanceof new of "
                                      "return throw typeof void yield",
                                      w, len, false));
            x->i = end;
            dot = false;
            continue;
        }
        if (c == '"' || c == '\'') {
            string_start(x, x->i, x->i);
            if (is_js(x) && x->st.mode == IN_CODE)
                x->st.flag = 1;
            dot = false;
            continue;
        }
        if (is_js(x)) {
            if (c == '`') {
                paint(x, x->i, x->i + 1, FACE_STRING);
                x->i++;
                template_rest(x);
                dot = false;
                continue;
            }
            if (c == '/' && !x->st.flag && regular_expression(x)) {
                x->st.flag = 1;
                dot = false;
                continue;
            }
            if (x->st.nest && c == '{') {
                x->st.braces[x->st.nest - 1]++;
            } else if (x->st.nest && c == '}') {
                if (x->st.braces[x->st.nest - 1] == 0) {
                    paint(x, x->i, x->i + 1, FACE_ESCAPE);
                    x->i++;
                    x->st.nest--;
                    template_rest(x);
                    dot = false;
                    continue;
                }
                x->st.braces[x->st.nest - 1]--;
            }
            if ((c == '+' || c == '-') && next == c)
                x->i++;
            else
                x->st.flag = c == ')' || c == ']';
        }
        dot = c == '.' && !(x->i > 0 && x->s[x->i - 1] == '.');
        x->i++;
    }
    if (is_c(x) && x->st.mode == IN_CODE && x->n && ends_with_backslash(x))
        x->st.flag = 1;
}

/* ---- Python ------------------------------------------------------------------------------- */

static bool python_prefix(const char *w, size_t n, bool *raw)
{
    char a = lower(w[0]), b = n > 1 ? lower(w[1]) : '\0';

    *raw = a == 'r' || b == 'r';
    if (n == 1)
        return a == 'r' || a == 'b' || a == 'f' || a == 'u';
    return n == 2 && ((a == 'r' && (b == 'b' || b == 'f')) || (b == 'r' && (a == 'b' || a == 'f')));
}

/* `match`, `case` and `type` are keywords only at the start of their statement. */
static bool soft_keyword(const struct lexer *x, size_t from, size_t end)
{
    size_t next = skip_blanks(x, end), k;
    const char *w = x->s + from;

    if (next == end || skip_blanks(x, 0) != from || next >= x->n)
        return false;
    if (listed("type", w, end - from, false))
        return word_end(x, next) > next && !is_digit(x->s[next]);
    if (!listed("match case", w, end - from, false) || one_of("=.,):]", x->s[next]))
        return false;
    for (k = x->n; k > next; k--)
        if (x->s[k - 1] == ':')
            return true;
    return false;
}

static void python_string(struct lexer *x, size_t from, size_t quote, bool raw)
{
    char q = x->s[quote];

    if (at(x, quote + 1) == q && at(x, quote + 2) == q) {
        paint(x, from, quote + 3, FACE_STRING);
        x->i = quote + 3;
        if (string_rest(x, q, 3, !raw))
            return;
        x->st.mode = IN_LONG_STRING;
        x->st.quote = (uint8_t)q;
        x->st.flag = raw;
        return;
    }
    paint(x, from, quote + 1, FACE_STRING);
    x->i = quote + 1;
    short_string(x, q, !raw);
}

static void python(struct lexer *x)
{
    bool dot = false;

    if (x->st.mode == IN_LONG_STRING) {
        if (string_rest(x, (char)x->st.quote, 3, !x->st.flag))
            memset(&x->st, 0, sizeof x->st);
    } else if (x->st.mode == IN_STRING) {
        bool raw = x->st.flag;
        x->st.flag = 0;
        short_string(x, (char)x->st.quote, !raw);
    } else if (at(x, skip_blanks(x, 0)) == '@') {
        size_t from = skip_blanks(x, 0), end = skip_blanks(x, from + 1);
        while (word_end(x, end) > end || at(x, end) == '.')
            end = at(x, end) == '.' ? end + 1 : word_end(x, end);
        paint(x, from, end, FACE_PREPROCESSOR);
        x->i = end;
    }
    while (x->i < x->n) {
        char c = x->s[x->i];
        size_t end;
        bool raw = false;

        if (c == '#') {
            paint(x, x->i, x->n, FACE_COMMENT);
            x->i = x->n;
            break;
        }
        if (starts_number(x)) {
            plain_number(x);
            dot = false;
            continue;
        }
        end = word_end(x, x->i);
        if (end > x->i) {
            const char *w = x->s + x->i;
            if ((at(x, end) == '"' || at(x, end) == '\'') && python_prefix(w, end - x->i, &raw)) {
                python_string(x, x->i, end, raw);
            } else {
                if (soft_keyword(x, x->i, end))
                    paint(x, x->i, end, FACE_KEYWORD);
                else if (!dot)
                    paint(x, x->i, end, (enum face)face_of_word(x->syntax, w, end - x->i));
                x->i = end;
            }
            dot = false;
            continue;
        }
        if (c == '"' || c == '\'')
            python_string(x, x->i, x->i, false);
        else
            x->i++;
        if (!is_blank(c))
            dot = c == '.';
    }
}

/* ---- SQL ---------------------------------------------------------------------------------- */

static void sql(struct lexer *x)
{
    bool dot = false;

    if (x->st.mode == IN_COMMENT)
        comment_rest(x);
    else if (x->st.mode == IN_VERBATIM)
        verbatim_rest(x, (char)x->st.quote, x->st.quote == '\'' ? FACE_STRING : FACE_TEXT);
    while (x->i < x->n) {
        char c = x->s[x->i], next = at(x, x->i + 1);
        size_t end;

        if (c == '-' && next == '-') {
            paint(x, x->i, x->n, FACE_COMMENT);
            x->i = x->n;
            break;
        }
        if (c == '/' && next == '*') {
            comment_start(x);
            continue;
        }
        if (starts_number(x) && !dot) {
            plain_number(x);
            continue;
        }
        end = word_end(x, x->i);
        if (end > x->i) {
            const char *w = x->s + x->i;
            if (at(x, end) == '\'' && end == x->i + 1 && one_of("nNxXbBeE", *w)) {
                paint(x, x->i, end + 1, FACE_STRING);
                x->i = end + 1;
                verbatim_rest(x, '\'', FACE_STRING);
            } else {
                if (!dot)
                    paint(x, x->i, end, (enum face)face_of_word(x->syntax, w, end - x->i));
                x->i = end;
            }
            dot = false;
            continue;
        }
        if (c == '\'' || c == '"' || c == '`') {
            enum face face = c == '\'' ? FACE_STRING : FACE_TEXT;
            paint(x, x->i, x->i + 1, face);
            x->i++;
            verbatim_rest(x, c, face);
        } else {
            x->i++;
        }
        if (!is_blank(c))
            dot = c == '.';
    }
}

/* ---- shell -------------------------------------------------------------------------------- */

/* $name, ${name}, $? and the like. False if the $ at the current place means nothing. */
static bool shell_variable(struct lexer *x)
{
    size_t k = x->i + 1;
    char c = at(x, k);

    if (c == '{') {
        k++;
        if (at(x, k) == '#' || at(x, k) == '!')
            k++;
    }
    if (one_of("?!#$@*-", c)) {
        k++;
    } else {
        while (k < x->n && (unsigned char)x->s[k] < 0x80 && cp_is_word((unsigned char)x->s[k]))
            k++;
    }
    if (k == x->i + 1)
        return false;
    if (c == '{' && at(x, k) == '}')
        k++;
    paint(x, x->i, k, FACE_TYPE);
    x->i = k;
    return true;
}

/* The rest of "text" with its variables, or of $'text', in which a backslash is special as well. */
static void shell_quoted(struct lexer *x, char quote)
{
    x->st.mode = IN_STRING;
    x->st.quote = (uint8_t)quote;
    while (x->i < x->n) {
        size_t from = x->i;
        char c = x->s[x->i];
        if (c == '\\') {
            x->i += x->i + 1 < x->n ? 2 : 1;
            paint(x, from, x->i, FACE_ESCAPE);
        } else if (c == quote) {
            x->i++;
            paint(x, from, x->i, FACE_STRING);
            x->st.mode = IN_CODE;
            x->st.quote = 0;
            return;
        } else if (c != '$' || quote != '"' || !shell_variable(x)) {
            x->i++;
            paint(x, from, x->i, FACE_STRING);
        }
    }
}

static void shell_single(struct lexer *x)
{
    x->st.mode = IN_RAW;
    x->st.end[0] = '\'';
    x->st.end_len = 1;
    raw_rest(x);
}

/* << word, <<- word, << 'word': remembers the word; the text starts in the next line. */
static void here_start(struct lexer *x)
{
    size_t k = x->i + 2, len = 0;
    bool tabs = at(x, k) == '-';
    char quote = '\0';
    char word[END_MAX];

    k = skip_blanks(x, k + tabs);
    if (at(x, k) == '\'' || at(x, k) == '"')
        quote = x->s[k++];
    else if (at(x, k) == '\\')
        k++;
    while (k < x->n && len < END_MAX &&
           (quote ? x->s[k] != quote : !one_of(" \t;&|<>()", x->s[k])))
        word[len++] = x->s[k++];
    if (len == 0 || len == END_MAX || is_digit(word[0])) {
        x->i += 2;
        return;
    }
    x->i = k + (quote != '\0');
    memcpy(x->st.end, word, len);
    x->st.end_len = (uint8_t)len;
    x->st.flag = tabs ? 2 : 1;
}

static void shell(struct lexer *x)
{
    bool command = true, start = true; /* a command or a word may start here */
    bool sum = false;                  /* between (( and )) */

    if (x->st.mode == IN_HERE) {
        size_t from = 0;
        while (x->st.flag == 2 && at(x, from) == '\t')
            from++;
        paint(x, 0, x->n, FACE_STRING);
        if (x->n - from == x->st.end_len && memcmp(x->s + from, x->st.end, x->n - from) == 0)
            memset(&x->st, 0, sizeof x->st);
        return;
    }
    if (x->st.mode == IN_STRING)
        shell_quoted(x, (char)x->st.quote);
    else if (x->st.mode == IN_RAW)
        raw_rest(x);
    if (x->i > 0)
        command = start = false;
    while (x->i < x->n) {
        char c = x->s[x->i];
        size_t end;

        if (is_blank(c)) {
            start = true;
            x->i++;
            continue;
        }
        if (c == '#' && start) {
            paint(x, x->i, x->n, FACE_COMMENT);
            x->i = x->n;
            break;
        }
        end = alnum_end(x, x->i);
        if (end > x->i) {
            enum face face = (enum face)face_of_word(x->syntax, x->s + x->i, end - x->i);
            char next = at(x, end);
            bool whole = start && (next == '\0' || one_of(" \t;&|()<>", next));
            bool number = whole && digits_end(x, x->i) == end;
            if (number)
                paint(x, x->i, end, FACE_NUMBER);
            else if (whole && face != FACE_TEXT &&
                     (command || listed("in do", x->s + x->i, end - x->i, false)))
                paint(x, x->i, end, face);
            else
                face = FACE_TEXT;
            command = face == FACE_KEYWORD &&
                      !listed("for case select function in exit return shift", x->s + x->i,
                              end - x->i, false);
            start = false;
            x->i = end;
            continue;
        }
        if (c == '\\') {
            x->i += 2;
        } else if (c == '"') {
            paint(x, x->i, x->i + 1, FACE_STRING);
            x->i++;
            shell_quoted(x, c);
        } else if (looking_at(x, x->i, "$'")) {
            paint(x, x->i, x->i + 2, FACE_STRING);
            x->i += 2;
            shell_quoted(x, '\'');
        } else if (c == '\'') {
            paint(x, x->i, x->i + 1, FACE_STRING);
            x->i++;
            shell_single(x);
        } else if (c == '$' && shell_variable(x)) {
            /* coloured */
        } else if (looking_at(x, x->i, "<<") && !looking_at(x, x->i, "<<<") && !x->st.flag &&
                   !sum) {
            here_start(x);
        } else {
            sum = looking_at(x, x->i, "((") || (sum && !looking_at(x, x->i, "))"));
            x->i++;
            if (looking_at(x, x->i - 1, "<<<"))
                x->i += 2;
            start = one_of(";&|()<>`!{", c);
            command = one_of(";&|()`!{", c);
            continue;
        }
        command = start = false;
    }
    if (x->i > x->n)
        x->i = x->n;
    if (x->st.flag && x->st.mode == IN_CODE)
        x->st.mode = IN_HERE;
}

/* ---- JSON, Makefile, Markdown ------------------------------------------------------------- */

static void json(struct lexer *x)
{
    while (x->i < x->n) {
        size_t from = x->i, end;

        if (x->s[x->i] == '"') {
            x->i++;
            paint(x, from, x->i, FACE_STRING);
            string_rest(x, '"', 1, true);
            if (at(x, skip_blanks(x, x->i)) == ':')
                paint(x, from, x->i, FACE_TYPE);
        } else if (starts_number(x)) {
            plain_number(x);
        } else if ((end = word_end(x, x->i)) > x->i) {
            paint(x, x->i, end, (enum face)face_of_word(x->syntax, x->s + x->i, end - x->i));
            x->i = end;
        } else {
            x->i++;
        }
    }
}

static void makefile(struct lexer *x)
{
    size_t first = skip_blanks(x, 0), end = first, k;
    bool recipe = at(x, 0) == '\t';

    if (x->st.mode == IN_LINE_COMMENT) {
        paint(x, 0, x->n, FACE_COMMENT);
        x->st.mode = ends_with_backslash(x) ? IN_LINE_COMMENT : IN_CODE;
        return;
    }
    while (end < x->n && (cp_is_word((unsigned char)x->s[end]) || x->s[end] == '-'))
        end++;
    if (!recipe && end > first && !x->st.flag && (end == x->n || is_blank(x->s[end])))
        paint(x, first, end, (enum face)face_of_word(x->syntax, x->s + first, end - first));
    if (!recipe && !x->st.flag) {
        for (k = first; k < x->n && !one_of(":=#$\"'", x->s[k]); k++)
            ;
        if (at(x, k) == ':' && at(x, k + 1) != '=' && !looking_at(x, k, "::="))
            paint(x, first, k, FACE_FUNCTION);
    }
    while (x->i < x->n) {
        char c = x->s[x->i], next = at(x, x->i + 1);
        if (c == '\\') {
            x->i += 2;
        } else if (c == '#' && !recipe) {
            paint(x, x->i, x->n, FACE_COMMENT);
            x->i = x->n;
            if (ends_with_backslash(x))
                x->st.mode = IN_LINE_COMMENT;
        } else if (c == '$' && next == '$') {
            x->i += 2;
        } else if (c == '$' && (next == '(' || next == '{')) {
            end = x->i + 2;
            while (end < x->n && !one_of("(){}$ \t,:", x->s[end]))
                end++;
            if (at(x, end) == ')' || at(x, end) == '}')
                end++;
            paint(x, x->i, end, FACE_TYPE);
            x->i = end;
        } else if (c == '$' && next) {
            paint(x, x->i, x->i + 2, FACE_TYPE);
            x->i += 2;
        } else {
            x->i++;
        }
    }
    x->i = x->n;
    x->st.flag = x->st.mode == IN_CODE && ends_with_backslash(x);
}

static size_t run_of(const struct lexer *x, size_t i, char c)
{
    size_t k = i;

    while (at(x, k) == c)
        k++;
    return k - i;
}

static void markdown(struct lexer *x)
{
    size_t first = skip_blanks(x, 0), len;
    char c = at(x, first);

    if (first < 4 && (c == '`' || c == '~') && (len = run_of(x, first, c)) >= 3) {
        if (x->st.mode == IN_CODE) {
            x->st.mode = IN_RAW;
            x->st.quote = (uint8_t)c;
            x->st.flag = (uint8_t)(len > 255 ? 255 : len);
            paint(x, 0, x->n, FACE_STRING);
            return;
        }
        if (x->st.quote == (uint8_t)c && len >= x->st.flag &&
            skip_blanks(x, first + len) == x->n) {
            memset(&x->st, 0, sizeof x->st);
            paint(x, 0, x->n, FACE_STRING);
            return;
        }
    }
    if (x->st.mode == IN_RAW) {
        paint(x, 0, x->n, FACE_STRING);
        return;
    }
    len = run_of(x, first, '#');
    if (first < 4 && len >= 1 && len <= 6 && (first + len == x->n || is_blank(x->s[first + len]))) {
        paint(x, first, x->n, FACE_HEADING);
        return;
    }
    if (c == '>') {
        paint(x, first, x->n, FACE_COMMENT);
        return;
    }
    if (one_of("-*+", c) && is_blank(at(x, first + 1))) {
        paint(x, first, first + 1, FACE_KEYWORD);
        x->i = first + 1;
    } else if (is_digit(c)) {
        size_t k = digits_end(x, first);
        if ((at(x, k) == '.' || at(x, k) == ')') && is_blank(at(x, k + 1))) {
            paint(x, first, k + 1, FACE_KEYWORD);
            x->i = k + 1;
        }
    }
    while (x->i < x->n) {
        if (x->s[x->i] == '\\') {
            x->i += 2;
        } else if (x->s[x->i] == '`') {
            size_t ticks = run_of(x, x->i, '`'), k = x->i + ticks;
            while (k < x->n && x->misses < MISS_LIMIT) {
                size_t more = run_of(x, k, '`');
                if (more == ticks)
                    break;
                k += more ? more : 1;
            }
            if (k < x->n && x->misses < MISS_LIMIT) {
                paint(x, x->i, k + ticks, FACE_STRING);
                x->i = k + ticks;
            } else {
                x->misses++;
                x->i += ticks;
            }
        } else {
            x->i++;
        }
    }
}

/* ---- interface ---------------------------------------------------------------------------- */

void syntax_init(struct syntax *s, const struct language *lang)
{
    memset(s, 0, sizeof *s);
    if (!lang)
        return;
    s->dialect = (int)(lang - languages);
    s->lang = lang;
    if (!load_words(s, words_of((enum dialect)s->dialect))) {
        s->lang = NULL;
        s->failed = true;
    }
}

void syntax_free(struct syntax *s)
{
    mem_free(s->words);
    mem_free(s->states);
    mem_free(s->slots);
    mem_free(s->state_at);
    memset(s, 0, sizeof *s);
}

uint32_t syntax_line(struct syntax *s, uint32_t state, const char *line, size_t n, uint8_t *faces)
{
    struct lexer x = {s, line, n, 0, faces, state_of(s, state), 0};
    uint32_t number;

    if (faces)
        memset(faces, FACE_TEXT, n);
    if (!s->lang)
        return 0;
    switch ((enum dialect)s->dialect) {
    case LANG_PYTHON: python(&x); break;
    case LANG_SQL: sql(&x); break;
    case LANG_SHELL: shell(&x); break;
    case LANG_JSON: json(&x); break;
    case LANG_MAKE: makefile(&x); break;
    case LANG_MARKDOWN: markdown(&x); break;
    default: c_like(&x); break;
    }
    if (faces)
        return 0; /* only the colours are wanted */
    number = state_number(s, &x.st);
    if (number == UINT32_MAX) {
        s->failed = true;
        s->lang = NULL;
        return 0;
    }
    return number;
}
