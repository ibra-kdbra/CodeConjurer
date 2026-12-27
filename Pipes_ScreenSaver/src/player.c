#include "player.h"

#include "keys.h"
#include "painter.h"
#include "program.h"
#include "terminal.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define MILLISECOND INT64_C(1000000)

/* A sequence of keys must be complete after this time. Longer is safer on slow
 * connections, but the Escape key has to answer within 100 milliseconds. */
#define SEQUENCE_TIME (50 * MILLISECOND)

/* While somebody pulls at the window, it is painted again at most this often. */
#define REPAINT_TIME (50 * MILLISECOND)

struct player {
    const struct scene *scene;
    const struct player_rules *rules;
    struct terminal terminal;
    struct painter painter;
    struct keys keys;

    struct text output; /* bytes for the terminal */
    size_t sent;        /* how many of them are written */

    int64_t due;         /* when the current picture should have appeared */
    int64_t painted;     /* when it did */
    int64_t end;         /* 0: no limit */
    int64_t undecided;   /* since when a sequence of keys is not complete */
    uint64_t delay;      /* milliseconds */
    uint64_t pictures;   /* calculated up to now */
    bool paused;
    bool repaint;        /* the terminal does not show the current picture */
    bool step_now;       /* the next picture must not wait */
    bool finished;       /* by a key */

    char failure[160];
};

static int64_t now(void)
{
    struct timespec time = { 0, 0 };
    (void)clock_gettime(CLOCK_MONOTONIC, &time); /* tried in player_run() */
    return (int64_t)time.tv_sec * 1000 * MILLISECOND + time.tv_nsec;
}

static bool fail(struct player *player, const char *what, int reason)
{
    if (reason == 0)
        snprintf(player->failure, sizeof player->failure, "%s", what);
    else
        snprintf(player->failure, sizeof player->failure, "%s: %s", what, strerror(reason));
    return false;
}

static bool no_memory(struct player *player)
{
    return fail(player, "not enough memory", 0);
}

static bool everything_sent(const struct player *player)
{
    return player->sent == player->output.size;
}

/* Writes as much as the terminal takes without waiting. */
static bool send_output(struct player *player)
{
    while (!everything_sent(player)) {
        ptrdiff_t count = terminal_write(&player->terminal, player->output.bytes + player->sent,
                                         player->output.size - player->sent);
        if (count < 0)
            return fail(player, "writing to the terminal failed", errno);
        if (count == 0)
            return true;
        player->sent += (size_t)count;
    }
    text_clear(&player->output);
    player->sent = 0;
    return true;
}

static bool resize_scene(struct player *player)
{
    int columns, rows;

    terminal_size(&columns, &rows);
    const struct picture *picture = player->scene->picture(player->scene->self);
    if (picture->cells != NULL && picture->columns == columns && picture->rows == rows)
        return true;
    switch (player->scene->resize(player->scene->self, columns, rows)) {
    case SCENE_NO_MEMORY:
        return no_memory(player);
    case SCENE_RESTARTS:
        player->step_now = true;
        break;
    case SCENE_CONTINUES:
        break;
    }
    return true;
}

/* What the terminal shows is not known any more: begins with an empty screen. */
static bool clear_screen(struct player *player)
{
    const struct picture *picture = player->scene->picture(player->scene->self);

    return painter_clear(&player->painter, picture->columns, picture->rows, &player->output)
        || no_memory(player);
}

static bool paint(struct player *player, int64_t time)
{
    painter_paint(&player->painter, player->scene->picture(player->scene->self), &player->output);
    player->painted = time;
    return !player->output.failed || no_memory(player);
}

/* Discards what the terminal has not taken, and sets it up for a full picture.
 * A sequence that was cut off is ended by the first byte of the next one. */
static void begin_output(struct player *player)
{
    text_clear(&player->output);
    player->sent = 0;
    text_string(&player->output, TERMINAL_BEGIN);
    player->repaint = true;
    player->painted = now() - REPAINT_TIME;
}

static bool stop_for_a_while(struct player *player, bool everybody)
{
    int64_t before = now();

    terminal_leave(&player->terminal);
    terminal_stop(everybody);
    if (!terminal_enter(&player->terminal))
        return fail(player, "cannot use the terminal again", errno);

    /* The time in which the program was stopped does not count. */
    int64_t away = now() - before;
    player->due += away;
    if (player->end != 0)
        player->end += away;
    player->keys = (struct keys){ 0 };
    begin_output(player);
    return true;
}

static int64_t time_of_next_picture(const struct player *player)
{
    int64_t delay = (int64_t)player->delay * MILLISECOND;
    int64_t stay = 0;

    if (player->scene->stay != NULL)
        stay = (int64_t)player->scene->stay(player->scene->self) * MILLISECOND;
    /* As many pictures as fit into the time, at least one. */
    return player->due + (stay > delay ? stay / delay * delay : delay);
}

/* Calculates and paints what is due. `all_done` is set after the last picture. */
static bool show(struct player *player, bool *all_done)
{
    int64_t time = now();
    int64_t next = time_of_next_picture(player);
    bool due = player->step_now || (!player->paused && time >= next);

    if (player->repaint && (due || time - player->painted >= REPAINT_TIME)) {
        if (!resize_scene(player) || !clear_screen(player))
            return false;
        player->repaint = false;
        due = due || player->step_now;
        if (!due)
            return paint(player, time);
    }
    if (!due)
        return true;

    if (player->rules->frames != 0 && player->pictures >= player->rules->frames) {
        *all_done = true;
        return true;
    }
    if (!player->scene->step(player->scene->self))
        return no_memory(player);
    ++player->pictures;
    /* A picture that is a little late does not delay the following ones. After a
     * longer interruption, or out of turn, the time starts anew. */
    player->due = player->step_now || time - next > next - player->due ? time : next;
    player->step_now = false;
    return paint(player, time);
}

uint64_t player_faster(uint64_t delay)
{
    delay = delay * 4 / 5;
    return delay > DELAY_LEAST ? delay : DELAY_LEAST;
}

uint64_t player_slower(uint64_t delay)
{
    delay += (delay + 3) / 4; /* rounded up, or 1 would stay 1 */
    return delay < DELAY_MOST ? delay : DELAY_MOST;
}

static bool use_key(struct player *player, int key)
{
    if (key == KEY_NOTHING)
        return true;
    if (player->rules->any_key) {
        player->finished = true;
        return true;
    }
    switch (key) {
    case 'q':
    case 'Q':
    case KEY_ESCAPE:
    case KEY_CONTROL_C:
        player->finished = true;
        break;
    case KEY_CONTROL_Z:
        return stop_for_a_while(player, true);
    case ' ':
    case 'p':
        player->paused = !player->paused;
        break;
    case '+':
        player->delay = player_faster(player->delay);
        break;
    case '-':
        player->delay = player_slower(player->delay);
        break;
    default:
        if (player->scene->key != NULL && player->scene->key(player->scene->self, key))
            player->step_now = true;
        break;
    }
    return true;
}

static bool read_keys(struct player *player, bool input)
{
    unsigned char bytes[4096];
    ptrdiff_t count = input ? terminal_read(&player->terminal, bytes, sizeof bytes) : 0;

    if (count == 0 && keys_undecided(&player->keys)) {
        if (now() - player->undecided >= SEQUENCE_TIME)
            return use_key(player, keys_give_up(&player->keys));
        return true;
    }
    for (ptrdiff_t i = 0; i < count && !player->finished; ++i)
        if (!use_key(player, keys_byte(&player->keys, bytes[i])))
            return false;
    if (count > 0)
        player->undecided = now();
    /* If the terminal is gone, a pause would last for ever. Writing the next
     * picture shows whether it is. */
    if (!player->terminal.has_keys)
        player->paused = false;
    return true;
}

static int64_t earlier(int64_t a, int64_t b)
{
    return a < b ? a : b;
}

/* True if there is input. */
static bool wait_for_news(const struct player *player)
{
    int64_t time = now();
    int64_t until = time + 1000 * MILLISECOND;

    if (everything_sent(player)) {
        if (!player->paused || player->step_now)
            until = earlier(until, player->step_now ? time : time_of_next_picture(player));
        if (player->repaint)
            until = earlier(until, player->painted + REPAINT_TIME);
    }
    if (player->end != 0)
        until = earlier(until, player->end);
    if (keys_undecided(&player->keys))
        until = earlier(until, player->undecided + SEQUENCE_TIME);
    return terminal_wait(&player->terminal, !everything_sent(player), until - time);
}

/* Returns true at a regular end; false after a failure, or with the signal that
 * ends the program. */
static bool play(struct player *player, int *deadly)
{
    for (;;) {
        struct terminal_news news = terminal_news();
        bool all_done = false;

        if (news.deadly != 0) {
            *deadly = news.deadly;
            return false;
        }
        if (news.stop) {
            if (!stop_for_a_while(player, false))
                return false;
        } else if (news.continued) {
            if (!terminal_take_again(&player->terminal))
                return fail(player, "cannot use the terminal again", errno);
            begin_output(player);
            continue; /* a signal may have come in the meantime */
        }
        if (news.resized)
            player->repaint = true;
        if (player->end != 0 && now() >= player->end)
            return true;

        if (!send_output(player))
            return false;
        if (everything_sent(player)
            && (!show(player, &all_done) || !send_output(player)))
            return false;
        if (all_done)
            return true;

        bool input = wait_for_news(player);
        if (!read_keys(player, input))
            return false;
        if (player->finished)
            return true;
    }
}

int player_run(const struct scene *scene, const struct glyph *glyphs, const struct player_rules *rules)
{
    struct player player = { .scene = scene, .rules = rules, .delay = rules->delay };
    struct timespec time;
    int deadly = 0;
    bool good = false;

    player.painter.glyphs = glyphs;
    player.painter.bold = rules->bold;
    if (clock_gettime(CLOCK_MONOTONIC, &time) != 0) {
        complain("there is no clock: %s", strerror(errno));
        return STATUS_FAILED;
    }

    /* The scene gets its size first: that can take a while or fail, and until
     * then the terminal is not touched. */
    if (resize_scene(&player)) {
        if (!terminal_enter(&player.terminal)) {
            fail(&player, "cannot use the terminal", errno);
        } else {
            begin_output(&player);
            player.step_now = true;
            if (rules->time != 0)
                player.end = now() + (int64_t)rules->time;
            good = play(&player, &deadly);
        }
    }

    terminal_leave(&player.terminal);
    painter_free(&player.painter);
    text_free(&player.output);
    if (deadly != 0)
        terminal_die(deadly);
    if (!good)
        complain("%s", player.failure);
    return good ? STATUS_DONE : STATUS_FAILED;
}
