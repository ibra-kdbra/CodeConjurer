#include "editor.h"

#include "mem.h"
#include "utf8.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MESSAGE_MS 2000
#define COLOUR_BUDGET ((size_t)2 << 20)

/* ---- start and end --------------------------------------------------------------------------- */

static void use_language(struct editor *e)
{
    const struct language *lang = e->options.syntax;
    size_t n = text_len(&e->doc.text, 0);
    const char *s = text_line(&e->doc.text, 0)->s;

    if (!e->options.syntax_given)
        lang = language_detect(e->name, n ? s : "", n);
    if (lang != e->doc.colours.syntax.lang)
        highlight_reset(&e->doc.colours, lang);
}

bool editor_init(struct editor *e, const struct options *options)
{
    memset(e, 0, sizeof *e);
    e->options = *options;
    e->rows = 24;
    e->cols = 80;
    e->redraw = true;
    if (!doc_init(&e->doc))
        return false;
    e->doc.tab_width = options->tab_width;
    e->doc.spaces = options->spaces;
    e->doc.autoclose = options->autoclose;
    use_language(e);
    editor_say(e, "Ctrl+S save   Ctrl+F find   Ctrl+Q quit   F1 all keys");
    return true;
}

void editor_free(struct editor *e)
{
    int kind, i;

    doc_free(&e->doc);
    finder_free(&e->finder);
    mem_free(e->name);
    mem_free(e->pending_name);
    mem_free(e->input.s);
    mem_free(e->with);
    for (kind = 0; kind < ASK_KINDS; kind++)
        for (i = 0; i < PAST_ANSWERS; i++)
            mem_free(e->past[kind][i].s);
}

void editor_say(struct editor *e, const char *format, ...)
{
    va_list args;

    va_start(args, format);
    vsnprintf(e->message, sizeof e->message, format, args);
    va_end(args);
    e->message_time = e->doc.now;
    e->message_read = false;
    e->redraw = true;
}

static void no_memory(struct editor *e)
{
    editor_say(e, "Not enough memory: nothing was changed");
}

static void check(struct editor *e, enum outcome result)
{
    if (result == NO_MEMORY)
        no_memory(e);
}

static char *copy_name(const char *s)
{
    size_t n = strlen(s) + 1;
    char *copy = mem_alloc(n);

    if (copy)
        memcpy(copy, s, n);
    return copy;
}

bool editor_open(struct editor *e, const char *path, char reason[REASON_SIZE])
{
    char *block, *name = copy_name(path);
    size_t n;
    bool missing;

    if (!name) {
        snprintf(reason, REASON_SIZE, "%.200s: not enough memory", path);
        return false;
    }
    if (file_read(path, &block, &n, &e->known, &missing, reason)) {
        if (!doc_load(&e->doc, block, n)) {
            mem_free(block);
            mem_free(name);
            snprintf(reason, REASON_SIZE, "%.400s: not enough memory for this file", path);
            return false;
        }
        e->is_protected = file_is_protected(path);
    } else if (!missing) {
        mem_free(name);
        return false;
    } else {
        editor_say(e, "New file. Ctrl+S saves it, F1 shows all keys");
    }
    mem_free(e->name);
    e->name = name;
    use_language(e);
    editor_mention_rescued(e);
    return true;
}

void editor_mention_rescued(struct editor *e)
{
    const char *rescued = e->name ? file_find_rescued(e->name) : NULL;

    if (rescued)
        editor_say(e, "Text from an interrupted session is in %s", rescued);
}

struct content editor_content(const struct editor *e)
{
    return (struct content){&e->doc.text, e->doc.bom ? "\xef\xbb\xbf" : "", doc_tail(&e->doc)};
}

/* ---- questions ------------------------------------------------------------------------------- */

const char *editor_label(const struct editor *e)
{
    switch (e->question) {
    case ASK_NAME: return "Save as: ";
    case ASK_LINE: return "Go to line: ";
    case ASK_FIND: return "Find: ";
    case ASK_REPLACE: return "Replace: ";
    case ASK_WITH: return "Replace with: ";
    default: return e->ask;
    }
}

static bool set_input(struct editor *e, const char *s, size_t n)
{
    if (!mem_reserve(&e->input.s, &e->input.room, n + 1, 1))
        return false;
    if (n)
        memcpy(e->input.s, s, n);
    e->input.len = e->input.at = n;
    return true;
}

static void ask(struct editor *e, enum question q, const char *start)
{
    if (!set_input(e, start, strlen(start))) {
        no_memory(e);
        e->quit_after_save = false;
        return;
    }
    e->question = q;
    e->past_at = 0;
    e->message[0] = '\0';
    e->literal = false;
}

static void ask_key(struct editor *e, enum question q, const char *text)
{
    e->question = q;
    e->message[0] = '\0';
    snprintf(e->ask, sizeof e->ask, "%s", text);
}

static void close_question(struct editor *e)
{
    e->question = ASK_NOTHING;
    e->quit_presses = 0;
    e->literal = false;
}

static void remember(struct editor *e)
{
    struct answer *past = e->past[e->question];
    char *copy;
    size_t n = e->input.len;

    if (n == 0 || (past[0].s && past[0].len == n && memcmp(past[0].s, e->input.s, n) == 0))
        return;
    copy = mem_alloc(n);
    if (!copy)
        return; /* only a convenience */
    memcpy(copy, e->input.s, n);
    mem_free(past[PAST_ANSWERS - 1].s);
    memmove(past + 1, past, (PAST_ANSWERS - 1) * sizeof *past);
    past[0] = (struct answer){copy, n};
}

/* ---- saving ---------------------------------------------------------------------------------- */

static void save_to(struct editor *e, const char *path, const struct file_look *allowed, bool risk);

static void ask_name(struct editor *e)
{
    ask(e, ASK_NAME, e->name ? e->name : "");
}

static void saved(struct editor *e, char *name, const struct save_job *job)
{
    size_t lines = doc_line_count(&e->doc);

    e->known = job->look;
    history_mark_saved(&e->doc.history);
    if (name != e->name) {
        mem_free(e->name);
        e->name = name;
        use_language(e);
    }
    e->is_protected = false;
    editor_say(e, "Saved %.400s: %zu line%s, %zu byte%s", name, lines, lines == 1 ? "" : "s",
               job->bytes, job->bytes == 1 ? "" : "s");
    if (e->quit_after_save)
        e->finished = true;
}

static void save_to(struct editor *e, const char *path, const struct file_look *allowed, bool risk)
{
    struct save_job *job = mem_alloc(sizeof *job);
    bool own = e->name && strcmp(path, e->name) == 0;
    char *name = own ? e->name : copy_name(path);
    enum save_result result = SAVE_FAILED;
    char text[600];

    close_question(e);
    if (!job || !name) {
        no_memory(e);
        goto done;
    }
    memset(job, 0, sizeof *job);
    job->path = name;
    job->content = editor_content(e);
    job->own_name = own;
    job->known = e->name ? &e->known : NULL;
    job->allowed = allowed;
    job->risk = risk;
    result = file_save(job);
    switch (result) {
    case SAVED:
        saved(e, name, job);
        name = e->name;
        break;
    case SAVE_WOULD_REPLACE:
    case SAVE_WOULD_LOSE:
    case SAVE_WOULD_RISK:
        /* `path` may be the pending name itself. */
        if (e->pending_name != path) {
            char *pending = copy_name(path);
            if (!pending) {
                no_memory(e);
                break;
            }
            mem_free(e->pending_name);
            e->pending_name = pending;
        }
        e->pending_look = job->look;
        if (result == SAVE_WOULD_REPLACE) {
            snprintf(text, sizeof text, "File exists. Replace it?  y yes, n no   (%.500s)", path);
            ask_key(e, ASK_OVERWRITE, text);
        } else if (result == SAVE_WOULD_LOSE) {
            ask_key(e, ASK_CHANGED,
                    "Changed by another program:  o overwrite, a save as, Esc cancel");
        } else {
            ask_key(e, ASK_RISK, "No place for a safety copy:  o overwrite, a save as, Esc cancel");
        }
        goto done; /* quit_after_save stays */
    case SAVE_FAILED:
        if (job->touched && own)
            e->known = job->look;
        if (own && (job->damaged || job->unsure))
            history_mark_unsaved(&e->doc.history); /* also if there was no change to save */
        if (job->damaged)
            editor_say(e, "%.480s; THE FILE IS DAMAGED. The text is still here%s%.500s",
                       job->reason, job->copy[0] ? " and in " : "", job->copy);
        else
            editor_say(e, "%s%s", job->unsure ? "" : "Not saved: ", job->reason);
        break;
    }
    e->quit_after_save = false;
done:
    if (result != SAVED && name != e->name)
        mem_free(name);
    mem_free(job);
}

static void answer_name(struct editor *e)
{
    const char *typed = e->input.s, *home;
    size_t n = e->input.len, head = 0;
    char *path;

    if (n == 0 || memchr(typed, '\0', n)) {
        editor_say(e, n ? "Not saved: a name cannot contain ^@" : "Not saved: no name given");
        close_question(e);
        e->quit_after_save = false;
        return;
    }
    home = n >= 2 && typed[0] == '~' && typed[1] == '/' ? getenv("HOME") : NULL;
    if (home && *home) {
        head = strlen(home);
        typed++;
        n--;
    }
    path = mem_alloc(head + n + 1);
    if (!path) {
        no_memory(e);
        close_question(e);
        e->quit_after_save = false;
        return;
    }
    if (head)
        memcpy(path, home, head);
    memcpy(path + head, typed, n);
    path[head + n] = '\0';
    save_to(e, path, NULL, false);
    mem_free(path);
}

/* ---- search ---------------------------------------------------------------------------------- */

static bool finder_from(struct editor *e, const char *s, size_t n)
{
    bool any = e->case_choice == 2 || (e->case_choice == 0 && !has_capital(s, n));

    if (finder_set(&e->finder, s, n, any))
        return true;
    no_memory(e);
    return false;
}

static void go_to_match(struct editor *e, struct pos p)
{
    e->match = p;
    e->match_found = true;
    e->marks = true;
    e->doc.selecting = false;
    doc_go(&e->doc, p);
}

static void show_match(struct editor *e, struct pos p)
{
    go_to_match(e, p);
    e->match_count = finder_count(&e->finder, &e->doc.text, p, &e->match_number);
}

static void no_match(struct editor *e)
{
    e->match_found = false;
    e->match_count = e->match_number = 0;
}

/* Looks for the match that comes after `from`; `from` itself counts if `here` is set. */
static bool search(struct editor *e, struct pos from, bool down, bool here)
{
    const struct text *t = &e->doc.text;
    struct pos p;
    /* From one match to the next the count stays, and counting takes a while in a long text. */
    bool next = e->question == ASK_FIND && e->match_found && !here &&
                pos_compare(from, e->match) == 0;
    size_t count = e->match_count, number = e->match_number;

    e->match_wrapped = false;
    if (next && count > 1) {
        bool last = number == (down ? count : 1);
        struct pos edge = {down ? 0 : t->count - 1, down ? 0 : SIZE_MAX};
        from = last ? edge : from;
        from.off += down && !last;
        if (down ? finder_forward(&e->finder, t, from, &p)
                 : finder_backward(&e->finder, t, from, &p)) {
            go_to_match(e, p);
            e->match_wrapped = last;
            e->match_number = last ? (down ? 1 : count) : down ? number + 1 : number - 1;
            return true;
        }
    }
    if (down) {
        from.off += !here;
        if (finder_forward(&e->finder, t, from, &p)) {
            show_match(e, p);
            return true;
        }
        e->match_wrapped = true;
        if (finder_forward(&e->finder, t, (struct pos){0, 0}, &p)) {
            show_match(e, p);
            return true;
        }
    } else {
        if (finder_backward(&e->finder, t, from, &p)) {
            show_match(e, p);
            return true;
        }
        e->match_wrapped = true;
        if (finder_backward(&e->finder, t, (struct pos){t->count - 1, SIZE_MAX}, &p)) {
            show_match(e, p);
            return true;
        }
    }
    no_match(e);
    return false;
}

/* Searches for what is in the input now, starting at the place where the search began. */
static void refresh_find(struct editor *e)
{
    if (!e->finder_stale)
        return;
    e->finder_stale = false;
    if (e->input.len == 0 || !finder_from(e, e->input.s, e->input.len)) {
        no_match(e);
        e->marks = false;
        doc_go(&e->doc, e->find_origin);
        return;
    }
    if (!search(e, e->find_origin, true, true))
        doc_go(&e->doc, e->find_origin);
}

void editor_find_note(const struct editor *e, char out[96])
{
    const char *wrapped = e->match_wrapped ? ", continued at the other end" : "";

    out[0] = '\0';
    if (e->question == ASK_FIND && e->input.len == 0)
        return;
    if (!e->match_found)
        snprintf(out, 96, "not found");
    else
        snprintf(out, 96, "%zu of %zu%s", e->match_number, e->match_count, wrapped);
}

static void find_again(struct editor *e, bool down)
{
    char note[96];

    if (e->finder.len == 0) {
        editor_say(e, "Nothing to search for yet: Ctrl+F");
        return;
    }
    search(e, e->doc.cursor, down, false);
    editor_find_note(e, note);
    editor_say(e, "%s", note);
}

/* ---- replace --------------------------------------------------------------------------------- */

static void replace_done(struct editor *e)
{
    close_question(e);
    e->marks = false;
    editor_say(e, e->replaced == 1 ? "Replaced 1 match" : "Replaced %zu matches", e->replaced);
}

/* Is a match at `p` still to be treated? The second part goes from the start of the text to the
 * place where the first one began, and must not touch what the first one has seen. */
static bool in_second_part(const struct editor *e, struct pos p)
{
    struct pos stop = {p.line, p.off + e->finder.len};

    return pos_compare(p, e->replace_origin) < 0 &&
           (!e->replace_has_limit || pos_compare(stop, e->replace_limit) <= 0);
}

static void ask_next_match(struct editor *e, struct pos from)
{
    struct pos p;

    if (!e->replace_second_part) {
        if (finder_forward(&e->finder, &e->doc.text, from, &p)) {
            if (!e->replace_has_limit) {
                e->replace_has_limit = true;
                e->replace_limit = p;
            }
            show_match(e, p);
            return;
        }
        e->replace_second_part = true;
        from = (struct pos){0, 0};
    }
    if (finder_forward(&e->finder, &e->doc.text, from, &p) && in_second_part(e, p)) {
        show_match(e, p);
        return;
    }
    if (e->question == ASK_THIS_ONE)
        replace_done(e);
}

static void replace_start(struct editor *e)
{
    size_t n = e->input.len;
    char *with = mem_alloc(n);

    if (!with) {
        no_memory(e);
        close_question(e);
        return;
    }
    memcpy(with, e->input.s, n);
    mem_free(e->with);
    e->with = with;
    e->with_len = n;
    e->replace_origin = e->doc.cursor;
    e->replace_second_part = e->replace_has_limit = false;
    e->replaced = 0;
    e->match_found = false;
    ask_key(e, ASK_THIS_ONE, "Replace this one?  y yes, n no, a all, q quit");
    ask_next_match(e, e->doc.cursor);
    if (e->question == ASK_NOTHING)
        editor_say(e, "not found");
}

static void replace_one(struct editor *e)
{
    struct pos a = e->match, b = {a.line, a.off + e->finder.len};
    size_t old = e->finder.len, fresh = e->with_len;

    if (doc_replace(&e->doc, a, b, e->with, fresh) != DID) {
        no_memory(e);
        close_question(e);
        return;
    }
    e->replaced++;
    if (e->replace_second_part) {
        /* The end of the second part moves with the text in front of it. */
        if (e->replace_origin.line == a.line)
            e->replace_origin.off = e->replace_origin.off < b.off
                                        ? a.off + fresh
                                        : e->replace_origin.off - old + fresh;
        if (e->replace_has_limit && e->replace_limit.line == a.line)
            e->replace_limit.off = e->replace_limit.off - old + fresh;
    }
    ask_next_match(e, (struct pos){a.line, a.off + fresh});
}

/* Replaces all matches in one line from `off` on. Returns false without memory. */
static bool replace_in_line(struct editor *e, size_t line, size_t off, bool second)
{
    const struct finder *f = &e->finder;
    const char *s = text_line(&e->doc.text, line)->s;
    size_t n = text_len(&e->doc.text, line), start, count = 0, first = 0, last = 0, used = 0, from;
    struct find_place p = {off, 0};
    char *out;
    bool ok;

    if (n == 0)
        return true;
    while (finder_next(f, s, n, &p, &start)) {
        if (second && !in_second_part(e, (struct pos){line, start}))
            break;
        if (count++ == 0)
            first = start;
        last = start + f->len;
        p.fits = 0;
    }
    if (count == 0)
        return true;
    if (e->with_len && count > (SIZE_MAX / 2 - (last - first)) / e->with_len)
        return false;
    out = mem_alloc(last - first + count * e->with_len);
    if (!out)
        return false;
    p = (struct find_place){off, 0};
    for (from = first; from < last; from = start + f->len) {
        finder_next(f, s, n, &p, &start);
        p.fits = 0;
        memcpy(out + used, s + from, start - from);
        used += start - from;
        memcpy(out + used, e->with, e->with_len);
        used += e->with_len;
    }
    ok = doc_step_change(&e->doc, (struct pos){line, first}, (struct pos){line, last}, out, used);
    mem_free(out);
    e->replaced += ok ? count : 0;
    return ok;
}

static void replace_rest(struct editor *e)
{
    size_t line, before = e->replaced;
    bool ok = true;

    doc_step_begin(&e->doc);
    if (!e->replace_second_part) {
        for (line = e->match.line; ok && line < e->doc.text.count; line++)
            ok = replace_in_line(e, line, line == e->match.line ? e->match.off : 0, false);
        e->match = (struct pos){0, 0};
    }
    for (line = e->match.line; ok && line <= e->replace_origin.line; line++)
        ok = replace_in_line(e, line, line == e->match.line ? e->match.off : 0, true);
    if (ok) {
        e->doc.cursor = e->replace_origin;
        doc_step_end(&e->doc);
        replace_done(e);
        return;
    }
    close_question(e);
    e->marks = false;
    if (doc_step_abort(&e->doc)) {
        e->replaced = before;
        no_memory(e);
    } else {
        editor_say(e, "Not enough memory: only %zu matches were replaced", e->replaced);
    }
}

/* ---- commands -------------------------------------------------------------------------------- */

int editor_text_rows(const struct editor *e)
{
    return e->rows >= 3 ? e->rows - 2 : e->rows > 1 && e->question ? e->rows - 1 : e->rows;
}

static void run_move(struct editor *e, int key, enum motion m)
{
    doc_move(&e->doc, m, (key & KEY_SHIFT) != 0, (size_t)editor_text_rows(e));
}

static void do_left(struct editor *e, int key) { run_move(e, key, MOVE_LEFT); }
static void do_right(struct editor *e, int key) { run_move(e, key, MOVE_RIGHT); }
static void do_up(struct editor *e, int key) { run_move(e, key, MOVE_UP); }
static void do_down(struct editor *e, int key) { run_move(e, key, MOVE_DOWN); }
static void do_word_left(struct editor *e, int key) { run_move(e, key, MOVE_WORD_LEFT); }
static void do_word_right(struct editor *e, int key) { run_move(e, key, MOVE_WORD_RIGHT); }
static void do_home(struct editor *e, int key) { run_move(e, key, MOVE_HOME); }
static void do_end(struct editor *e, int key) { run_move(e, key, MOVE_LINE_END); }
static void do_text_start(struct editor *e, int key) { run_move(e, key, MOVE_TEXT_START); }
static void do_text_end(struct editor *e, int key) { run_move(e, key, MOVE_TEXT_END); }

static void do_page_up(struct editor *e, int key)
{
    size_t page = (size_t)editor_text_rows(e);

    e->top = e->top > page ? e->top - page : 0;
    run_move(e, key, MOVE_PAGE_UP);
}

static void do_page_down(struct editor *e, int key)
{
    size_t page = (size_t)editor_text_rows(e), count = e->doc.text.count;
    size_t last = count > page ? count - page : 0;

    if (e->top < last)
        e->top = last - e->top > page ? e->top + page : last;
    run_move(e, key, MOVE_PAGE_DOWN);
}

static void do_save(struct editor *e, int key)
{
    (void)key;
    if (e->options.read_only)
        editor_say(e, "Opened read-only: nothing can be saved");
    else if (e->name)
        save_to(e, e->name, NULL, false);
    else
        ask_name(e);
}

static void do_save_as(struct editor *e, int key)
{
    (void)key;
    if (e->options.read_only)
        editor_say(e, "Opened read-only: nothing can be saved");
    else
        ask_name(e);
}

static void do_quit(struct editor *e, int key)
{
    (void)key;
    if (!doc_changed(&e->doc)) {
        e->finished = true;
        return;
    }
    ask_key(e, ASK_QUIT, "Unsaved changes:  s save, d discard, Esc cancel");
    e->quit_presses = 1;
}

static void do_find(struct editor *e, int key)
{
    (void)key;
    e->find_origin = e->doc.cursor;
    e->case_choice = 0;
    e->match_wrapped = false;
    no_match(e);
    ask(e, ASK_FIND, "");
    e->finder_stale = false;
    e->marks = false;
    doc_unselect(&e->doc);
}

static void do_find_next(struct editor *e, int key)
{
    (void)key;
    find_again(e, true);
}

static void do_find_previous(struct editor *e, int key)
{
    (void)key;
    find_again(e, false);
}

static void do_replace(struct editor *e, int key)
{
    (void)key;
    e->case_choice = 0;
    doc_unselect(&e->doc);
    ask(e, ASK_REPLACE, "");
}

static void do_go_to(struct editor *e, int key)
{
    (void)key;
    ask(e, ASK_LINE, "");
}

static void do_undo(struct editor *e, int key)
{
    enum outcome r = doc_undo(&e->doc);

    (void)key;
    check(e, r);
    if (r == NOTHING)
        editor_say(e, "Nothing to undo");
}

static void do_redo(struct editor *e, int key)
{
    enum outcome r = doc_redo(&e->doc);

    (void)key;
    check(e, r);
    if (r == NOTHING)
        editor_say(e, "Nothing to redo");
}

static void do_select_all(struct editor *e, int key)
{
    (void)key;
    doc_select_all(&e->doc);
}

static void do_copy(struct editor *e, int key)
{
    enum outcome r = doc_copy(&e->doc);

    (void)key;
    check(e, r);
    e->send_clip = r == DID && e->options.osc52;
    if (r == DID && !e->doc.selecting)
        editor_say(e, "Copied the line");
}

static void do_cut(struct editor *e, int key)
{
    enum outcome r = doc_cut(&e->doc);

    (void)key;
    check(e, r);
    e->send_clip = r == DID && e->options.osc52;
}

static void do_paste(struct editor *e, int key) { (void)key; check(e, doc_paste(&e->doc)); }
static void do_enter(struct editor *e, int key) { (void)key; check(e, doc_enter(&e->doc)); }
static void do_tab(struct editor *e, int key) { (void)key; check(e, doc_tab(&e->doc)); }
static void do_untab(struct editor *e, int key) { (void)key; check(e, doc_untab(&e->doc)); }
static void do_delete(struct editor *e, int key) { (void)key; check(e, doc_delete(&e->doc)); }

static void do_backspace(struct editor *e, int key)
{
    (void)key;
    check(e, doc_backspace(&e->doc));
}

static void do_literal(struct editor *e, int key)
{
    (void)key;
    e->literal = true;
    if (!e->question)
        editor_say(e, "The next key is inserted as it is");
}

static void do_suspend(struct editor *e, int key)
{
    (void)key;
    e->suspend = true;
}

static void do_help(struct editor *e, int key)
{
    (void)key;
    e->help = true;
    e->help_top = 0;
}

static void do_escape(struct editor *e, int key)
{
    (void)key;
    doc_unselect(&e->doc);
}

static void do_nothing(struct editor *e, int key)
{
    (void)e, (void)key;
}

struct binding {
    int key;
    void (*run)(struct editor *e, int key);
    const char *help; /* NULL: another key for the command before it */
    enum { SELECTS = 1, CHANGES = 2 } flags;
};

#define C(letter) (KEY_CTRL | (letter))

/* The help is made from this table, in this order. */
static const struct binding bindings[] = {
    {C('s'), do_save, "save", 0},
    {C('o'), do_save_as, "save as", 0},
    {KEY_F12, do_save_as, NULL, 0},
    {C('q'), do_quit, "quit", 0},
    {C('f'), do_find, "find", 0},
    {KEY_F3, do_find_next, "next match", 0},
    {KEY_SHIFT | KEY_F3, do_find_previous, "previous match", 0},
    {C('r'), do_replace, "find and replace", CHANGES},
    {C('g'), do_go_to, "go to line or line:col", 0},
    {C('z'), do_undo, "undo", CHANGES},
    {C('y'), do_redo, "redo", CHANGES},
    {C('a'), do_select_all, "select all", 0},
    {C('c'), do_copy, "copy selection or line", 0},
    {C('x'), do_cut, "cut selection or line", CHANGES},
    {C('v'), do_paste, "paste", CHANGES},
    {KEY_LEFT, do_left, "move", SELECTS},
    {KEY_RIGHT, do_right, NULL, SELECTS},
    {KEY_UP, do_up, NULL, SELECTS},
    {KEY_DOWN, do_down, NULL, SELECTS},
    {C(KEY_LEFT), do_word_left, "word by word", SELECTS},
    {C(KEY_RIGHT), do_word_right, NULL, SELECTS},
    {KEY_HOME, do_home, "start, end of line", SELECTS},
    {KEY_END, do_end, NULL, SELECTS},
    {KEY_PAGE_UP, do_page_up, "one screen", SELECTS},
    {KEY_PAGE_DOWN, do_page_down, NULL, SELECTS},
    {C(KEY_HOME), do_text_start, "start, end of text", SELECTS},
    {C(KEY_END), do_text_end, NULL, SELECTS},
    {KEY_SHIFT, do_nothing, "with these: select", 0},
    {KEY_ENTER, do_enter, "new line, same indent", CHANGES},
    {C('j'), do_enter, NULL, CHANGES},
    {KEY_TAB, do_tab, "indent", CHANGES},
    {KEY_SHIFT | KEY_TAB, do_untab, "indent less", CHANGES},
    {KEY_BACKSPACE, do_backspace, "delete left", CHANGES},
    {C('h'), do_backspace, NULL, CHANGES},
    {KEY_DELETE, do_delete, "delete right", CHANGES},
    {C('k'), do_literal, "insert next key as is", CHANGES},
    {KEY_ESCAPE, do_escape, "unselect, cancel", 0},
    {KEY_ALT | 'z', do_suspend, "to the shell; fg: back", 0},
    {KEY_F1, do_help, "this help", 0},
    {C('l'), do_nothing, "draw the screen again", 0},
};

#undef C
#define BINDINGS (sizeof bindings / sizeof bindings[0])

static const struct binding *find_binding(int key)
{
    size_t i;

    for (i = 0; i < BINDINGS; i++)
        if (bindings[i].key == key ||
            ((bindings[i].flags & SELECTS) && bindings[i].key == (key & ~KEY_SHIFT)))
            return &bindings[i];
    return NULL;
}

bool editor_help(size_t i, char keys[64], const char **text)
{
    size_t k;
    char name[32];

    for (k = 0; k < BINDINGS; k++)
        if (bindings[k].help && i-- == 0)
            break;
    if (k == BINDINGS)
        return false;
    *text = bindings[k].help;
    keys[0] = '\0';
    do {
        size_t used = strlen(keys);
        key_name(bindings[k].key, name);
        snprintf(keys + used, 64 - used, "%s%s", used ? ", " : "", name);
        k++;
    } while (k < BINDINGS && !bindings[k].help);
    return true;
}

int editor_help_columns(const struct editor *e)
{
    return e->cols >= 78 ? 2 : 1;
}

/* First entry that may stand at the top without leaving room at the end. */
size_t editor_help_last(const struct editor *e)
{
    size_t count = 0, k, room = (size_t)editor_text_rows(e) * (size_t)editor_help_columns(e);

    for (k = 0; k < BINDINGS; k++)
        count += bindings[k].help != NULL;
    return count > room ? count - room : 0;
}

/* Keys while the help is shown: these scroll, all others end it. */
static void help_key(struct editor *e, int key)
{
    size_t page = (size_t)editor_text_rows(e), last = editor_help_last(e), top = e->help_top;

    if (key == KEY_DOWN || key == KEY_PAGE_DOWN)
        top += key == KEY_DOWN ? 1 : page;
    else if (key == KEY_UP || key == KEY_PAGE_UP)
        top = top <= page && key == KEY_PAGE_UP ? 0 : top ? top - (key == KEY_UP ? 1 : page) : 0;
    else
        last = 0;
    e->help = last > 0;
    e->help_top = top < last ? top : last;
}

/* The byte or character for a key after Ctrl+K; returns its length. */
static size_t literal_bytes(int key, char out[4])
{
    int base = key & ~KEY_MODIFIERS;

    if (key < 0x200000 && key >= 0)
        return utf8_encode((uint32_t)key, out);
    out[0] = '\0';
    if (key == KEY_ENTER)
        out[0] = '\r';
    else if (key == KEY_TAB)
        out[0] = '\t';
    else if (key == KEY_BACKSPACE)
        out[0] = 0x7f;
    else if (key == KEY_ESCAPE)
        out[0] = 0x1b;
    else if ((key & KEY_MODIFIERS) == KEY_CTRL && base >= 'a' && base <= 'z')
        out[0] = (char)(base - 'a' + 1);
    else if ((key & KEY_MODIFIERS) == KEY_CTRL && base < 0x80 && strchr("\\]^_", base) && base)
        out[0] = (char)(base & 0x1f);
    else if (key != (KEY_CTRL | ' '))
        return 0;
    return 1;
}

static void text_key(struct editor *e, int key)
{
    const struct binding *b;
    char raw[4];
    size_t n;

    if (e->literal) {
        e->literal = false;
        n = literal_bytes(key, raw);
        if (n)
            check(e, doc_insert_raw(&e->doc, raw, n));
        return;
    }
    e->marks = false;
    b = find_binding(key);
    if (e->options.read_only && ((b && (b->flags & CHANGES)) || (!b && key < KEY_NONE))) {
        editor_say(e, "Opened read-only: the text cannot be changed");
        return;
    }
    if (b)
        b->run(e, key);
    else if (key >= ' ' && key < KEY_NONE)
        check(e, doc_type(&e->doc, (uint32_t)key));
}

/* ---- answers --------------------------------------------------------------------------------- */

static void input_changed(struct editor *e)
{
    e->finder_stale = e->question == ASK_FIND;
}

static void input_insert(struct editor *e, const char *s, size_t n)
{
    struct input *in = &e->input;
    size_t i;

    if (!mem_reserve(&in->s, &in->room, in->len + n + 1, 1)) {
        no_memory(e);
        return;
    }
    memmove(in->s + in->at + n, in->s + in->at, in->len - in->at);
    for (i = 0; i < n; i++)
        in->s[in->at + i] = s[i];
    in->len += n;
    in->at = cluster_snap(in->s, in->len, in->at + n);
    input_changed(e);
}

/* Text from a paste: only its first line, without control characters. */
static void input_paste(struct editor *e, const char *s, size_t n)
{
    char *clean = mem_alloc(n);
    size_t i, used = 0;

    if (!clean) {
        no_memory(e);
        return;
    }
    for (i = 0; i < n && s[i] != '\n' && s[i] != '\r'; i++)
        if ((unsigned char)s[i] >= 0x20 && s[i] != 0x7f)
            clean[used++] = s[i];
    input_insert(e, clean, used);
    mem_free(clean);
}

static void input_remove(struct editor *e, size_t from, size_t to)
{
    struct input *in = &e->input;

    memmove(in->s + from, in->s + to, in->len - to);
    in->len -= to - from;
    in->at = cluster_snap(in->s, in->len, from);
    input_changed(e);
}

static void input_past(struct editor *e, int step)
{
    const struct answer *past = e->past[e->question];
    int next = e->past_at + step;

    if (next < 0 || next > PAST_ANSWERS || (next > 0 && !past[next - 1].s))
        return;
    if (set_input(e, next ? past[next - 1].s : "", next ? past[next - 1].len : 0))
        e->past_at = next;
}

bool editor_parse_place(const char *s, size_t n, size_t *line, size_t *column)
{
    size_t *to = line, i, digits = 0;

    *line = *column = 0;
    for (i = 0; i < n; i++) {
        if (s[i] >= '0' && s[i] <= '9') {
            size_t digit = (size_t)(s[i] - '0');
            *to = *to > (SIZE_MAX - digit) / 10 ? SIZE_MAX : *to * 10 + digit;
            digits++;
        } else if (s[i] == ':' && to == line && digits) {
            to = column;
            digits = 0;
        } else {
            return false;
        }
    }
    return digits > 0 && *line > 0 && (to == line || *column > 0);
}

bool editor_go_to(struct editor *e, size_t line, size_t column)
{
    struct doc *d = &e->doc;
    const char *s;

    if (line == 0 || line > d->text.count) {
        editor_say(e, "There is no such line; the text has %zu line%s", d->text.count,
                   d->text.count == 1 ? "" : "s");
        return false;
    }
    s = text_line(&d->text, line - 1)->s;
    doc_unselect(d);
    doc_go(d, (struct pos){line - 1, column ? offset_of(s ? s : "", text_len(&d->text, line - 1),
                                                        column - 1, d->tab_width)
                                            : 0});
    return true;
}

static void answer(struct editor *e)
{
    size_t line, column;

    if (e->question != ASK_FIND)
        remember(e);
    switch (e->question) {
    case ASK_NAME:
        answer_name(e);
        break;
    case ASK_LINE:
        if (editor_parse_place(e->input.s, e->input.len, &line, &column))
            editor_go_to(e, line, column);
        else
            editor_say(e, "Not a line number: write 12 or 12:5");
        close_question(e);
        break;
    case ASK_FIND:
        if (e->input.len == 0) {
            /* An empty input repeats the last search. */
            if (e->finder.len && set_input(e, e->finder.what, e->finder.len))
                e->finder_stale = true;
        } else if (e->match_found) {
            search(e, e->match, true, false);
        }
        break;
    case ASK_REPLACE:
        if (e->input.len == 0) {
            close_question(e);
            editor_say(e, "Nothing to replace");
        } else if (finder_from(e, e->input.s, e->input.len)) {
            ask(e, ASK_WITH, "");
        } else {
            close_question(e);
        }
        break;
    case ASK_WITH:
        replace_start(e);
        break;
    default:
        break;
    }
}

static void cancel(struct editor *e)
{
    if (e->question == ASK_FIND) {
        doc_go(&e->doc, e->find_origin);
        e->marks = false;
    }
    if (e->question == ASK_THIS_ONE) {
        replace_done(e);
        return;
    }
    e->quit_after_save = false;
    close_question(e);
}

static void input_key(struct editor *e, int key)
{
    struct input *in = &e->input;
    char raw[4];
    size_t n;

    if (e->literal) {
        e->literal = false;
        n = literal_bytes(key, raw);
        if (n && raw[0] != '\n')
            input_insert(e, raw, n);
        return;
    }
    if (key >= ' ' && key < KEY_NONE) {
        input_insert(e, raw, utf8_encode((uint32_t)key, raw));
        return;
    }
    /* The other keys need the result of the search so far. */
    refresh_find(e);
    switch (key) {
    case KEY_ENTER: answer(e); return;
    case KEY_ESCAPE:
    case KEY_CTRL | 'c': cancel(e); return;
    case KEY_CTRL | 'k': do_literal(e, key); return;
    case KEY_CTRL | 'v': input_paste(e, e->doc.clip, e->doc.clip_len); return;
    case KEY_LEFT:
        if (in->at)
            in->at = cluster_prev(in->s, in->len, in->at);
        return;
    case KEY_RIGHT:
        if (in->at < in->len)
            in->at += cluster_at(in->s, in->len, in->at, 0, 8).len;
        return;
    case KEY_HOME: in->at = 0; return;
    case KEY_END: in->at = in->len; return;
    case KEY_BACKSPACE:
    case KEY_CTRL | 'h':
        if (in->at)
            input_remove(e, cluster_prev(in->s, in->len, in->at), in->at);
        return;
    case KEY_DELETE:
        if (in->at < in->len)
            input_remove(e, in->at, in->at + cluster_at(in->s, in->len, in->at, 0, 8).len);
        return;
    default: break;
    }
    if (e->question != ASK_FIND) {
        if (key == KEY_UP)
            input_past(e, 1);
        else if (key == KEY_DOWN)
            input_past(e, -1);
        return;
    }
    switch (key) {
    case KEY_DOWN:
    case KEY_F3:
        answer(e);
        break;
    case KEY_UP:
    case KEY_SHIFT | KEY_F3:
        if (e->match_found)
            search(e, e->match, false, false);
        break;
    case KEY_CTRL | 'j':
    case KEY_TAB:
        close_question(e);
        e->marks = e->match_found;
        break;
    case KEY_CTRL | 't':
        e->case_choice = e->finder.any_case ? 1 : 2;
        e->finder_stale = true;
        break;
    default: break;
    }
}

static void choice_key(struct editor *e, int key)
{
    struct pos after = {e->match.line, e->match.off + e->finder.len};

    if (key == KEY_ESCAPE || key == (KEY_CTRL | 'c')) {
        cancel(e);
        return;
    }
    switch (e->question) {
    case ASK_QUIT:
        if (key == 's') {
            e->quit_after_save = true;
            close_question(e);
            if (e->name)
                save_to(e, e->name, NULL, false);
            else
                ask_name(e);
        } else if (key == 'd') {
            e->finished = true;
        } else if (key == 'c') {
            cancel(e);
        } else if (key == (KEY_CTRL | 'q')) {
            if (++e->quit_presses >= 3)
                e->finished = true;
            else
                snprintf(e->ask, sizeof e->ask,
                         "Unsaved changes:  Ctrl+Q again discards them, s save, Esc cancel");
        }
        break;
    case ASK_OVERWRITE:
        if (key == 'y')
            save_to(e, e->pending_name, &e->pending_look, false);
        else if (key == 'n')
            cancel(e);
        break;
    case ASK_CHANGED:
    case ASK_RISK:
        if (key == 'o')
            save_to(e, e->pending_name, &e->pending_look, e->question == ASK_RISK);
        else if (key == 'a')
            ask_name(e);
        else if (key == 'c')
            cancel(e);
        break;
    case ASK_THIS_ONE:
        if (key == 'y')
            replace_one(e);
        else if (key == 'n')
            ask_next_match(e, after);
        else if (key == 'a')
            replace_rest(e);
        else if (key == 'q')
            replace_done(e);
        break;
    default:
        break;
    }
}

/* ---- events ---------------------------------------------------------------------------------- */

static void start_event(struct editor *e, int64_t now)
{
    e->doc.now = now;
    e->redraw = true;
    if (now - e->message_time >= MESSAGE_MS)
        e->message[0] = '\0';
    else
        e->message_read = true;
}

void editor_event(struct editor *e, const struct event *event, int64_t now)
{
    enum question before = e->question;

    if (event->kind == EVENT_REPORT)
        return;
    start_event(e, now);
    if (e->help) {
        help_key(e, event->kind == EVENT_KEY ? event->key : KEY_NONE);
    } else if (event->kind == EVENT_PASTE) {
        if (event->cut)
            editor_say(e, "Not enough memory: nothing was pasted");
        else if (ASK_WITH_TEXT(e->question))
            input_paste(e, event->text, event->len);
        else if (e->question == ASK_NOTHING && e->options.read_only)
            editor_say(e, "Opened read-only: the text cannot be changed");
        else if (e->question == ASK_NOTHING)
            check(e, doc_insert_foreign(&e->doc, event->text, event->len, false));
        e->literal = false;
    } else if (e->question == ASK_NOTHING) {
        text_key(e, event->key);
    } else if (ASK_WITH_TEXT(e->question)) {
        input_key(e, event->key);
    } else {
        choice_key(e, event->key);
    }
    if (before == ASK_FIND && e->question != ASK_FIND)
        e->finder_stale = false;
    if (e->doc.colours.syntax.failed) {
        e->doc.colours.syntax.failed = false;
        editor_say(e, "Not enough memory for colours");
    }
}

bool editor_burst(struct editor *e, const char *s, size_t n, int64_t now)
{
    if (e->question != ASK_NOTHING || e->help || e->literal || e->options.read_only)
        return false;
    start_event(e, now);
    e->marks = false;
    check(e, doc_insert_foreign(&e->doc, s, n, true));
    return true;
}

int editor_tick(struct editor *e, int64_t now)
{
    int64_t left = e->message_time + MESSAGE_MS - now;

    e->doc.now = now;
    if (!e->message[0] || !e->message_read)
        return -1;
    if (left > 0)
        return (int)left;
    e->message[0] = '\0';
    e->redraw = true;
    return -1;
}

void editor_resize(struct editor *e, int rows, int cols)
{
    e->rows = rows < 1 ? 1 : rows;
    e->cols = cols < 1 ? 1 : cols;
    e->redraw = true;
}

/* ---- view ------------------------------------------------------------------------------------ */

/* Does the line go on behind column `limit`? */
static bool reaches_beyond(const struct editor *e, struct pos p, size_t col, size_t limit)
{
    const char *s = text_line(&e->doc.text, p.line)->s;
    size_t n = text_len(&e->doc.text, p.line);

    while (p.off < n) {
        struct cluster c = cluster_at(s, n, p.off, col, e->doc.tab_width);
        col += (size_t)c.width;
        if (col > limit)
            return true;
        p.off += c.len;
    }
    return false;
}

static void scroll(struct editor *e)
{
    struct pos p = e->doc.cursor;
    size_t rows = (size_t)editor_text_rows(e), cols = (size_t)e->cols;
    size_t count = e->doc.text.count, col = doc_column(&e->doc, p), width = 1;
    size_t n = text_len(&e->doc.text, p.line), marks = cols >= 4;

    if (p.line < e->top)
        e->top = e->top - p.line > rows ? p.line - (p.line < rows / 2 ? p.line : rows / 2) : p.line;
    else if (p.line >= e->top + rows)
        e->top = p.line - e->top > 2 * rows ? p.line - rows / 2 : p.line - rows + 1;
    if (e->top >= count)
        e->top = count - 1;

    if (p.off < n) {
        struct cluster c =
            cluster_at(text_line(&e->doc.text, p.line)->s, n, p.off, col, e->doc.tab_width);
        if (c.kind != CLUSTER_TAB)
            width = (size_t)c.width < cols ? (size_t)c.width : cols;
    }
    if (col < e->left + (e->left > 0 ? marks : 0)) {
        e->left = col < cols - cols / 4 ? 0 : col - cols / 4;
    } else if (col + width > e->left + cols ||
               (marks && col + width == e->left + cols &&
                reaches_beyond(e, p, col, e->left + cols))) {
        size_t want = col + width + marks + (marks ? cols / 4 : 0);
        e->left = want > cols ? want - cols : 0;
        if (e->left + marks > col)
            e->left = col > marks ? col - marks : 0;
    }
}

bool editor_prepare(struct editor *e)
{
    refresh_find(e);
    scroll(e);
    return highlight_advance(&e->doc.colours, &e->doc.text,
                             e->top + (size_t)editor_text_rows(e), COLOUR_BUDGET);
}
