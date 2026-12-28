/* Any file content, any keys, any size of the window. Without a fuzzing engine the program makes up
 * its own inputs for a few seconds' worth of rounds; with clang and -DMOJAN_FUZZER=ON it is a target
 * for libFuzzer. The checks are those of the sanitizers and that undo leads back to the start. */
#include "support.h"
#include "vt.h"

#include "mem.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

static int refuse_open(const char *path, int flags, mode_t mode)
{
    (void)path, (void)flags, (void)mode;
    errno = EROFS;
    return -1;
}

static void draw(struct editor *e, struct screen *now, struct screen *next, struct vt *t, bool known,
                 enum colour_mode mode)
{
    struct output o;
    struct screen swap;

    memset(&o, 0, sizeof o);
    editor_prepare(e);
    CHECK(screen_resize(next, e->rows, e->cols));
    screen_draw(next, e);
    screen_update(&o, known ? now : NULL, next, mode);
    vt_feed(t, o.s, o.len);
    CHECK_NUMBER(t->errors, 0);
    mem_free(o.s);
    swap = *now;
    *now = *next;
    *next = swap;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    static struct system_calls no_files;
    size_t languages, text_size, i, n;
    const struct language *l = language_list(&languages);
    struct editor *e;
    struct decoder d;
    struct event event;
    struct screen now, next;
    struct vt t;
    int rows, cols;
    int64_t time = 0;
    bool known = false;
    char *start, *end;

    if (size < 6 || size > 100000)
        return 0;
    no_files = real_calls;
    no_files.open = refuse_open;
    sys = &no_files;
    rows = 1 + data[0] % 30;
    cols = 1 + data[1] % 100;
    text_size = (size_t)(data[2] | data[3] << 8) % (size - 5);
    e = start_editor((const char *)data + 6, text_size, "none");
    highlight_reset(&e->doc.colours, data[4] % (languages + 1) ? &l[data[4] % (languages + 1) - 1]
                                                               : NULL);
    e->doc.tab_width = 1 + data[5] % 16;
    e->doc.spaces = data[5] >> 4 & 1;
    data += 6 + text_size;
    size -= 6 + text_size;
    decoder_init(&d);
    memset(&now, 0, sizeof now);
    memset(&next, 0, sizeof next);
    vt_init(&t, rows, cols);
    editor_resize(e, rows, cols);
    start = doc_bytes(&e->doc, &n);
    for (i = 0; i < size && !e->finished; i++) {
        if (data[i] == 0xfe && i + 2 < size) {
            /* 0xfe never occurs in keys: here it stands for a new size. */
            rows = 1 + data[i + 1] % 30;
            cols = 1 + data[i + 2] % 100;
            editor_resize(e, rows, cols);
            vt_resize(&t, rows, cols);
            known = false;
            i += 2;
        } else if (data[i] == 0xfd) {
            time += 700;
            while (decoder_wait(&d) >= 0)
                if (decoder_timeout(&d, &event))
                    editor_event(e, &event, time);
            editor_tick(e, time);
        } else if (decoder_feed(&d, data[i], &event)) {
            editor_event(e, &event, ++time);
        } else {
            continue;
        }
        draw(e, &now, &next, &t, known, (enum colour_mode)(size % 4));
        known = true;
    }
    if (!e->finished) {
        size_t m;
        e->question = ASK_NOTHING;
        while (doc_undo(&e->doc) == DID)
            ;
        end = doc_bytes(&e->doc, &m);
        CHECK_BYTES(end, m, start, n);
        free(end);
    }
    free(start);
    vt_free(&t);
    screen_free(&now);
    screen_free(&next);
    decoder_free(&d);
    stop_editor(e);
    sys = &real_calls;
    return 0;
}

#ifndef MOJAN_FUZZER
int main(int argc, char **argv)
{
    static const char *const pieces[] = {
        "\033[A", "\033[B", "\033[C", "\033[D", "\033[1;2A", "\033[1;2B", "\033[1;2C", "\033[1;5D",
        "\033[H", "\033[F", "\033[5~", "\033[6~", "\033[3~", "\177", "\r", "\t", "\033[Z", "\x01",
        "\x03", "\x18", "\x16", "\x1a", "\x1a", "\x19", "\x06", "\x12", "\x07", "\x0f", "\x0b",
        "\033OP", "\033OR", "\033[1;2R", "\033", "\xfd", "\xfe\x01\x02", "\xfe\x17\x4f", "/*", "*/",
        "\"\"\"", "`${", "a", "aa", "int ", "(", ")", "[", "{", "}", "'", "\"", "\\", "\xe6\xbc\xa2",
        "\xcc\x81", "\xf0\x9f\x98\x80", "\xe2\x80\x8d", "y", "n", "q", "1", ":", "\n", "\r\n", "\x13",
        "\033[200~", "\033[201~", "R\"(", ")\"", "<<EOF\n", "EOF\n", "#", "\xff", "\0\0",
    };
    struct random r = {argc > 2 ? strtoull(argv[2], NULL, 10) : 1};
    int rounds = argc > 1 ? atoi(argv[1]) : 3000, round;
    static uint8_t data[4000];

    for (round = 0; round < rounds && !failures; round++) {
        size_t n = 6, want = 6 + random_below(&r, 1 + random_below(&r, 1500)), i;
        for (i = 0; i < 6; i++)
            data[i] = (uint8_t)random_next(&r);
        data[3] = (uint8_t)random_below(&r, 2);
        while (n < want) {
            const char *p = pieces[random_below(&r, sizeof pieces / sizeof pieces[0])];
            size_t len = *p ? strlen(p) : 2;
            if (random_below(&r, 10) == 0) {
                data[n++] = (uint8_t)random_next(&r);
                continue;
            }
            memcpy(data + n, p, len);
            n += len;
        }
        LLVMFuzzerTestOneInput(data, n);
        if (failures)
            printf("in round %d\n", round);
    }
    return finish("fuzz");
}
#endif
