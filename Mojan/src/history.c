#include "history.h"

#include "mem.h"

#include <string.h>

/* Bytes that are put before others in one record, so that holding down Backspace in a very long
 * text stays cheap. */
#define JOIN_LIMIT 4096
#define PAUSE_MS 3000
/* What the C library needs for each block besides its content, roughly. */
#define BLOCK_COST 16

void history_init(struct history *h, size_t limit)
{
    memset(h, 0, sizeof *h);
    h->limit = limit;
    h->fresh = true;
}

static void step_free(struct step *s)
{
    size_t i;

    for (i = 0; i < s->count; i++)
        mem_free(s->v[i].bytes);
    mem_free(s->v);
}

/* Counts the memory of a step again after its text has got `more` bytes of room. */
static void count_memory(struct history *h, struct step *s, size_t more)
{
    size_t now;

    s->text += more;
    now = sizeof *s + BLOCK_COST + s->room * sizeof *s->v + s->text;
    h->bytes = h->bytes - s->bytes + now;
    s->bytes = now;
}

static void cut(struct history *h, size_t count)
{
    while (h->count > count) {
        h->bytes -= h->v[--h->count].bytes;
        step_free(&h->v[h->count]);
    }
}

void history_free(struct history *h)
{
    cut(h, 0);
    mem_free(h->v);
    memset(h, 0, sizeof *h);
}

void history_forget(struct history *h)
{
    cut(h, 0);
    h->done = 0;
    h->saved = SIZE_MAX;
    h->sealed = true;
}

void history_begin(struct history *h, enum step_kind kind, struct pos cursor, int tail, int64_t now)
{
    const struct step *last = h->done ? &h->v[h->done - 1] : NULL;

    h->fresh = kind == STEP_OTHER || !last || h->sealed || h->done != h->count ||
               last->kind != kind || pos_compare(last->after, cursor) != 0 ||
               h->saved == h->done || now - h->last_time > PAUSE_MS;
    h->sealed = false;
    h->last_time = now;
    h->kind = kind;
    h->before = cursor;
    h->tail_before = tail;
}

char *history_prepare(struct history *h, struct pos at, struct pos to, size_t gone, size_t came)
{
    struct step *step = h->fresh ? NULL : &h->v[h->done - 1];
    struct change *last = step && step->count ? &step->v[step->count - 1] : NULL;
    size_t room = last ? last->room : 0;

    memset(&h->spare, 0, sizeof h->spare);
    memset(&h->spare_step, 0, sizeof h->spare_step);
    h->join = JOIN_NOT;
    if (last && gone == 0 && last->came &&
        pos_compare(at, pos_after(last->at, last->bytes + last->gone, last->came)) == 0) {
        /* pos_after() reads the whole record; typing stays linear because records are cut. */
        if (last->gone + last->came < JOIN_LIMIT) {
            h->join = JOIN_BEHIND;
            if (!mem_reserve(&last->bytes, &last->room, last->gone + last->came + came, 1))
                return NULL;
            count_memory(h, step, last->room - room);
            return last->bytes;
        }
    }
    if (last && came == 0 && last->came == 0 && last->gone + gone < JOIN_LIMIT &&
        pos_compare(to, last->at) == 0) {
        h->join = JOIN_BEFORE;
        if (!mem_reserve(&last->bytes, &last->room, last->gone + gone, 1))
            return NULL;
        count_memory(h, step, last->room - room);
        return last->bytes + last->gone;
    }
    if (came > SIZE_MAX - gone)
        return NULL;
    h->spare.bytes = mem_alloc(gone + came);
    if (!h->spare.bytes)
        return NULL;
    h->spare.room = gone + came;
    if (h->fresh) {
        /* Most steps have one change only. */
        h->spare_step.v = mem_alloc(sizeof *h->spare_step.v);
        h->spare_step.room = 1;
        if (h->spare_step.v && mem_reserve(&h->v, &h->room, h->done + 1, sizeof *h->v))
            return h->spare.bytes;
        mem_free(h->spare_step.v);
        h->spare_step.v = NULL;
    } else if (mem_reserve(&step->v, &step->room, step->count + 1, sizeof *step->v)) {
        count_memory(h, step, 0);
        return h->spare.bytes;
    }
    mem_free(h->spare.bytes);
    h->spare.bytes = NULL;
    return NULL;
}

void history_cancel(struct history *h)
{
    if (h->join == JOIN_NOT) {
        mem_free(h->spare.bytes);
        mem_free(h->spare_step.v);
    }
    h->spare.bytes = NULL;
    h->spare_step.v = NULL;
}

/* Once there is too much, an eighth of the memory is made free, so that the remaining steps do
 * not have to be moved again at the next change. */
static void drop_oldest(struct history *h)
{
    size_t n = 0;

    if (h->bytes <= h->limit)
        return;
    while (h->bytes > h->limit - h->limit / 8 && n + 1 < h->done) {
        h->bytes -= h->v[n].bytes;
        step_free(&h->v[n++]);
    }
    if (n == 0)
        return;
    memmove(h->v, h->v + n, (h->count - n) * sizeof *h->v);
    h->count -= n;
    h->done -= n;
    h->saved = h->saved == SIZE_MAX || h->saved < n ? SIZE_MAX : h->saved - n;
}

void history_commit(struct history *h, struct pos at, size_t gone, const char *s, size_t came)
{
    struct step *step;
    struct change *c;

    if (h->fresh) {
        if (h->saved != SIZE_MAX && h->saved > h->done)
            h->saved = SIZE_MAX;
        cut(h, h->done);
        step = &h->v[h->done];
        *step = h->spare_step;
        step->before = h->before;
        step->tail_before = h->tail_before;
        step->kind = h->kind;
        h->count = ++h->done;
        h->fresh = false;
    }
    step = &h->v[h->done - 1];
    if (h->join == JOIN_BEHIND) {
        c = &step->v[step->count - 1];
        if (came)
            memcpy(c->bytes + c->gone + c->came, s, came);
        c->came += came;
    } else if (h->join == JOIN_BEFORE) {
        char part[JOIN_LIMIT];
        c = &step->v[step->count - 1];
        memcpy(part, c->bytes + c->gone, gone);
        memmove(c->bytes + gone, c->bytes, c->gone);
        memcpy(c->bytes, part, gone);
        c->gone += gone;
        c->at = at;
    } else {
        c = &step->v[step->count++];
        *c = h->spare;
        c->at = at;
        c->gone = gone;
        c->came = came;
        if (came)
            memcpy(c->bytes + gone, s, came);
        count_memory(h, step, c->room + BLOCK_COST);
    }
    h->spare.bytes = NULL;
    h->spare_step.v = NULL;
}

void history_end(struct history *h, struct pos cursor, int tail)
{
    if (!h->fresh) {
        h->v[h->done - 1].after = cursor;
        h->v[h->done - 1].tail_after = tail;
    }
    drop_oldest(h);
}

void history_drop_last(struct history *h)
{
    h->done--;
    cut(h, h->done);
    h->sealed = true;
}

void history_mark_saved(struct history *h)
{
    h->saved = h->done;
    h->sealed = true;
}

void history_mark_unsaved(struct history *h)
{
    h->saved = SIZE_MAX;
}

bool history_is_saved(const struct history *h)
{
    return h->saved == h->done;
}
