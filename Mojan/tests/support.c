#include "support.h"

#include "mem.h"

#include <stdlib.h>
#include <string.h>

int failures;

void fail(const char *file, int line, const char *what)
{
    if (failures++ < 30)
        printf("%s:%d: failed: %s\n", file, line, what);
}

void check_number(const char *file, int line, const char *what, long long got, long long wanted)
{
    if (got == wanted)
        return;
    if (failures++ < 30)
        printf("%s:%d: %s is %lld, not %lld\n", file, line, what, got, wanted);
}

static void show(const char *label, const char *s, size_t n)
{
    size_t i;

    printf("  %s \"", label);
    for (i = 0; i < n && i < 400; i++) {
        unsigned char c = (unsigned char)s[i];
        if (c == '\n')
            printf("\\n");
        else if (c < 0x20 || c == '"' || c == '\\' || c >= 0x7f)
            printf("\\x%02x", c);
        else
            putchar(c);
    }
    printf("\"%s\n", i < n ? " ..." : "");
}

void check_bytes(const char *file, int line, const char *what, const char *got, size_t n,
                 const char *wanted, size_t m)
{
    if (n == m && memcmp(got, wanted, n) == 0)
        return;
    if (failures++ < 30) {
        printf("%s:%d: wrong %s\n", file, line, what);
        show("got   ", got, n);
        show("wanted", wanted, m);
    }
}

void check_text(const char *file, int line, const struct doc *d, const char *wanted, size_t n)
{
    size_t len;
    char *got = doc_bytes(d, &len);

    check_bytes(file, line, "text", got, len, wanted, n);
    free(got);
}

int finish(const char *name)
{
    if (failures)
        printf("%s: %d checks failed\n", name, failures);
    else
        printf("%s: all checks passed\n", name);
    return failures != 0;
}

uint32_t random_next(struct random *r)
{
    r->state = r->state * 6364136223846793005ull + 1442695040888963407ull;
    return (uint32_t)(r->state >> 33);
}

size_t random_below(struct random *r, size_t n)
{
    return random_next(r) % n;
}

char *doc_bytes(const struct doc *d, size_t *n)
{
    size_t total = doc_byte_count(d), used = 0, i;
    char *s = malloc(total + 1);

    if (d->bom) {
        memcpy(s, "\xef\xbb\xbf", 3);
        used = 3;
    }
    for (i = 0; i < d->text.count; i++) {
        const struct line *l = text_line(&d->text, i);
        if (l->len)
            memcpy(s + used, l->s, l->len);
        used += l->len;
    }
    strcpy(s + used, doc_tail(d));
    used += strlen(doc_tail(d));
    CHECK_NUMBER(used, total);
    *n = used;
    return s;
}

void load_doc(struct doc *d, const char *s, size_t n)
{
    char *block = mem_alloc(n);

    memcpy(block, s, n);
    CHECK(doc_load(d, block, n));
}

struct options default_options(void)
{
    struct options o;

    memset(&o, 0, sizeof o);
    o.tab_width = 4;
    o.autoclose = true;
    return o;
}

struct editor *start_editor(const char *text, size_t n, const char *syntax)
{
    struct editor *e = malloc(sizeof *e);
    struct options o = default_options();

    o.syntax_given = syntax != NULL;
    o.syntax = syntax ? language_by_name(syntax) : NULL;
    CHECK(editor_init(e, &o));
    if (n)
        load_doc(&e->doc, text, n);
    return e;
}

void press_keys(struct editor *e, const char *keys)
{
    struct replay_error error;

    if (!replay_run(e, keys, strlen(keys), &error)) {
        printf("keys: %zu:%zu: %s: %s\n", error.line, error.column, error.what, keys);
        failures++;
    }
}

void stop_editor(struct editor *e)
{
    editor_free(e);
    free(e);
}

static const char *dump(struct editor *e, enum dump what)
{
    static char buffer[1 << 20];
    FILE *file = tmpfile();
    size_t n;

    CHECK(file && replay_dump(e, what, file));
    rewind(file);
    n = fread(buffer, 1, sizeof buffer - 1, file);
    buffer[n] = '\0';
    fclose(file);
    return buffer;
}

const char *screen_text(struct editor *e)
{
    return dump(e, DUMP_SCREEN);
}

const char *screen_colours(struct editor *e)
{
    return dump(e, DUMP_COLOURS);
}

const char *row_of(const char *screen, int row)
{
    static char rows[4][8192];
    static int turn;
    char *out = rows[turn = (turn + 1) % 4];
    size_t n;

    while (row-- > 0 && (screen = strchr(screen, '\n')) != NULL)
        screen++;
    if (!screen)
        return "(no such row)";
    for (n = 0; screen[n] && screen[n] != '\n' && n < sizeof rows[0] - 1; n++)
        out[n] = screen[n];
    out[n] = '\0';
    return out;
}
