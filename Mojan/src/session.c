#include "session.h"

#include "keys.h"
#include "mem.h"
#include "terminal.h"
#include "utf8.h"

#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define FRAME_MS 15        /* pictures do not follow each other faster */
#define SIZE_WAIT_MS 500   /* for the answer of a terminal that is asked for its size */
#define BURST 32           /* so many characters at once were not typed */
#define BURST_GAP_MS 20
#define CLIP_LIMIT 74000   /* xterm ignores longer ones */

struct session {
    struct editor *e;
    enum colour_mode mode;
    struct decoder decoder;
    struct screen now, next;    /* on the terminal, and being drawn */
    bool known;                 /* `now` is what the terminal shows */
    struct output out;
    size_t sent;
    char in[65536];
    size_t in_at, in_len;
    int64_t in_time, burst_time, frame_time;
    int64_t size_until;         /* the terminal has been asked for its size; 0: no */
    bool more_colours;
    bool gone;                  /* the terminal has disappeared */
};

static struct editor *running; /* for the case of a crash */

static void rescue_after_crash(void)
{
    struct content c;

    if (!running || !doc_changed(&running->doc))
        return;
    c = editor_content(running);
    file_rescue(running->name, &c);
}

static void forget_output(struct session *s)
{
    s->out.len = s->sent = 0;
    s->out.failed = false;
}

static void new_size(struct session *s, int rows, int cols)
{
    /* The next picture is drawn as a whole. If memory is short, the old size stays in use. */
    screen_resize(&s->next, rows, cols);
    s->known = false;
    editor_resize(s->e, s->next.rows, s->next.cols);
}

static void find_size(struct session *s, int64_t now)
{
    static const char question[] = "\033[999;999H\033[6n";
    int rows, cols;

    if (terminal_size(&rows, &cols)) {
        s->size_until = 0;
        new_size(s, rows, cols);
        return;
    }
    if (s->size_until)
        return;
    output_add(&s->out, question, sizeof question - 1);
    s->decoder.expects_report = true;
    s->size_until = now + SIZE_WAIT_MS;
}

static void send_clip(struct session *s)
{
    static const char digits[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const unsigned char *p = (const unsigned char *)s->e->doc.clip;
    size_t n = s->e->doc.clip_len, i;

    s->e->send_clip = false;
    if (n > CLIP_LIMIT) {
        editor_say(s->e, "Copied, but too large for the clipboard of the terminal");
        return;
    }
    output_add(&s->out, "\033]52;c;", 7);
    for (i = 0; i < n; i += 3) {
        unsigned v = (unsigned)p[i] << 16 | (i + 1 < n ? (unsigned)p[i + 1] << 8 : 0) |
                     (i + 2 < n ? p[i + 2] : 0);
        char four[4] = {digits[v >> 18], digits[v >> 12 & 63],
                        i + 1 < n ? digits[v >> 6 & 63] : '=', i + 2 < n ? digits[v & 63] : '='};
        output_add(&s->out, four, 4);
    }
    output_add(&s->out, "\a", 1);
}

static void draw(struct session *s, int64_t now)
{
    struct screen swap;

    s->more_colours = !editor_prepare(s->e);
    s->e->redraw = false;
    if (!screen_resize(&s->next, s->e->rows, s->e->cols))
        return;
    screen_draw(&s->next, s->e);
    screen_update(&s->out, s->known ? &s->now : NULL, &s->next, s->mode);
    if (s->out.failed) {
        /* Try again with the next key; the text is not affected. */
        forget_output(s);
        s->known = false;
        return;
    }
    swap = s->now;
    s->now = s->next;
    s->next = swap;
    s->known = true;
    s->frame_time = now;
}

static void send(struct session *s)
{
    while (s->sent < s->out.len) {
        ptrdiff_t put = terminal_write(s->out.s + s->sent, s->out.len - s->sent);
        if (put < 0) {
            s->gone = true;
            return;
        }
        if (put == 0)
            return;
        s->sent += (size_t)put;
    }
    forget_output(s);
}

/* Length of the ordinary text at the start of `p`. */
static size_t text_run(const char *p, size_t n)
{
    size_t i = 0;

    while (i < n) {
        unsigned char c = (unsigned char)p[i];
        uint32_t cp;
        size_t len = 1;
        if (c >= 0x80) {
            len = utf8_decode(p + i, n - i, &cp);
            if (len == 0 || cp < 0xa0)
                break;
        } else if ((c < 0x20 && c != '\t' && c != '\r' && c != '\n') || c == 0x7f) {
            break;
        }
        i += len;
    }
    return i;
}

static void take_event(struct session *s, const struct event *event, int64_t now)
{
    if (event->kind == EVENT_REPORT) {
        int rows, cols;
        if (s->size_until || !terminal_size(&rows, &cols)) {
            s->size_until = 0;
            new_size(s, event->row, event->col);
        }
        return;
    }
    if (event->kind == EVENT_KEY && event->key == (KEY_CTRL | 'l'))
        s->known = false;
    editor_event(s->e, event, now);
    if (s->e->send_clip)
        send_clip(s);
}

static void take_input(struct session *s, int64_t now)
{
    struct event event;

    while (s->in_at < s->in_len && !s->e->finished && !s->e->suspend) {
        const char *p = s->in + s->in_at;
        size_t left = s->in_len - s->in_at;
        bool fast = now - s->burst_time <= BURST_GAP_MS;

        if ((fast || left >= BURST) && decoder_wait(&s->decoder) < 0) {
            size_t run = text_run(p, left);
            if (run >= (fast ? 1 : BURST) && editor_burst(s->e, p, run, now)) {
                s->in_at += run;
                s->burst_time = now;
                continue;
            }
        }
        s->in_at++;
        if (decoder_feed(&s->decoder, (unsigned char)*p, &event))
            take_event(s, &event, now);
    }
}

static void read_input(struct session *s, int64_t now)
{
    ssize_t got = read(terminal_input(), s->in, sizeof s->in);

    if (got > 0) {
        s->in_at = 0;
        s->in_len = (size_t)got;
        s->in_time = now;
    } else if (got == 0 || (errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
        s->gone = true;
    }
}

static int shorter(int a, int64_t b)
{
    if (b < 0)
        b = 0;
    return a < 0 || b < a ? (int)b : a;
}

/* Waits until something happens. */
static void wait_for_events(struct session *s, int64_t now, int wait)
{
    struct pollfd p[3] = {{terminal_input(), POLLIN, 0},
                          {signals_input(), POLLIN, 0},
                          {terminal_output(), POLLOUT, 0}};
    int sequence = decoder_wait(&s->decoder);
    struct event event;

    if (sequence >= 0)
        wait = shorter(wait, s->in_time + sequence - now);
    if (s->size_until)
        wait = shorter(wait, s->size_until - now);
    if (poll(p, s->sent < s->out.len ? 3 : 2, wait) < 0)
        return; /* interrupted by a signal, or short of memory: the next round tries again */
    now = clock_ms();
    if (p[1].revents)
        signals_drain();
    if (p[0].revents & POLLIN) {
        read_input(s, now);
        return;
    }
    if ((p[0].revents | p[2].revents) & (POLLHUP | POLLERR | POLLNVAL)) {
        s->gone = true;
        return;
    }
    if (sequence >= 0 && now - s->in_time >= sequence && decoder_timeout(&s->decoder, &event))
        take_event(s, &event, now);
}

static void stop_and_go_on(struct session *s, bool group)
{
    forget_output(s);
    s->size_until = 0;
    terminal_stop();
    signals_stop_here(group);
    if (signals_end() == 0 && terminal_start())
        signals_take_continue();
    s->known = false;
}

static void end_by_signal(struct session *s, int sig)
{
    const char *rescued = NULL;
    char text[4600];
    bool changed = doc_changed(&s->e->doc);

    if (changed) {
        struct content c = editor_content(s->e);
        rescued = file_rescue(s->e->name, &c);
    }
    terminal_stop();
    if (changed && !s->gone) {
        snprintf(text, sizeof text, rescued ? "mojan: unsaved text is in %s\n" : "mojan: %s\n",
                 rescued ? rescued : "the unsaved text could not be written to any file");
        terminal_say(text);
    }
    signals_die(sig);
}

int session_run(struct editor *e, enum colour_mode mode)
{
    static struct session session;
    struct session *s = &session;
    int64_t now = clock_ms();

    s->e = e;
    s->mode = mode;
    s->burst_time = -1000;
    decoder_init(&s->decoder);
    if (!screen_resize(&s->now, 24, 80) || !screen_resize(&s->next, 24, 80)) {
        fputs("mojan: not enough memory\n", stderr);
        return 1;
    }
    running = e;
    signals_catch(rescue_after_crash);
    terminal_start();
    e->message_time = now;
    find_size(s, now);

    while (!e->finished) {
        int wait;

        if (signals_end())
            end_by_signal(s, signals_end());
        if (s->gone)
            end_by_signal(s, SIGHUP);
        if (e->suspend || signals_take_stop()) {
            stop_and_go_on(s, e->suspend);
            e->suspend = false;
            find_size(s, clock_ms());
            continue;
        }
        if (signals_take_continue()) {
            /* The shell has changed the modes while the program stood still. */
            terminal_start();
            s->known = false;
            e->redraw = true;
            find_size(s, clock_ms());
            continue;
        }
        if (signals_take_resize())
            find_size(s, clock_ms());

        now = clock_ms();
        if (s->size_until && now >= s->size_until) {
            s->size_until = 0;
            s->decoder.expects_report = false;
            new_size(s, 24, 80);
        }
        wait = editor_tick(e, now);
        take_input(s, now);
        if (e->finished || e->suspend)
            continue;
        if ((e->redraw || !s->known || s->more_colours) && !s->size_until && s->out.len == 0) {
            if (now - s->frame_time >= FRAME_MS || s->frame_time == 0)
                draw(s, now);
            if (e->redraw || !s->known)
                wait = shorter(wait, s->frame_time + FRAME_MS - now);
            else if (s->more_colours)
                wait = 0;
        }
        send(s);
        if (!s->gone)
            wait_for_events(s, now, wait);
    }
    terminal_stop();
    running = NULL;
    decoder_free(&s->decoder);
    screen_free(&s->now);
    screen_free(&s->next);
    mem_free(s->out.s);
    return 0;
}
