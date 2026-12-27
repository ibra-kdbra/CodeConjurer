/*
 * The order of events in a run, and why it can be killed at any point:
 *
 * 1. Before the first change the state file is replaced by one that is marked as unfinished and holds a random
 *    token. All temporary names contain the token, so the next run can tell them from everything else.
 * 2. New files are completed under temporary names. For a group of them the state file is then replaced by one
 *    that announces the inode, size and time of each. Only after that they get their final names. So the next run
 *    finds out for each name whether the new file, the old file or something foreign is there.
 * 3. Files are renamed before the pages that link to them, pages from the innermost directory outwards, and
 *    whatever is no longer needed is removed at the very end. So links in the output work all the time, except to
 *    a name that changes from a file to a directory or back.
 * 4. The last state file has no token. It says exactly what is there.
 */
#include "platform.h"

#include "files.h"
#include "publish.h"
#include "report.h"
#include "source.h"
#include "state.h"
#include "text.h"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define STATE_FILE ".staticpagegen.state"
#define NEW_STATE_FILE ".staticpagegen.state.new"
#define LOCK_FILE ".staticpagegen.lock"
#define TEMPORARY_START ".staticpagegen-"
#define TEMPORARY_END ".tmp"

#define BLOCK_SIZE ((size_t)128 * 1024)
#define SNIFF_SIZE ((size_t)8192)
/* A group of files gets its final names when it has this many bytes. The number of files is limited, too. */
#define GROUP_BYTES ((int64_t)256 * 1024 * 1024)
#define GROUP_FILES 64
/* File systems may keep times in steps of up to two seconds. */
#define TIME_STEP 2
#define COPY_ATTEMPTS 3

/* Something under a temporary name. */
struct staged {
    struct node *node;
    char *name;
    enum thing thing; /* NOTHING until it is complete */
    struct stamp stamp;
    struct stamp source_stamp;
    bool recent;
    bool binary;
};

/* The two ways a message about a failure can end. */
#define KEPT "the output of an earlier run stays"
#define LEFT_OUT "left out"

struct counts {
    unsigned long copied, pages, dirs, removed, unchanged;
};

struct run {
    const struct settings *set;
    struct report report;
    struct template *templates[KIND_COUNT];
    time_t started;
    int output;
    int lock;
    struct source source;
    int source_dir;

    struct state state;
    struct buf saved;  /* what the state file contains; empty if it is missing or not usable */
    bool announced;    /* the state file is marked as unfinished and holds the token of this run */
    bool writing_state;
    char token[TOKEN_LENGTH + 1];
    unsigned long temporary_count;
    bool leftovers;    /* a temporary file could not be removed; the next run needs the token to find it */
    bool stop;         /* no more changes */

    /* The kind that is being made. */
    enum kind kind;
    struct node *root;
    struct walker walker;
    struct staged *staged;
    size_t staged_count, staged_capacity, staged_limit;
    int64_t staged_bytes;
    bool page_lost;    /* a page that others may already link to could not get its name */
    bool pages_again;  /* the pages are written once more because of that; everything about them has been said */
    struct counts counts;

    char *block;
    struct page_entry *entries;
    size_t entry_capacity;
    struct buf path, other_path; /* for messages */
};

static struct run *active;

const char *publish_dir_name(enum kind kind)
{
    return kind == KIND_WEB ? "xhtml" : "gopher";
}

void publish_interrupt(void)
{
    files_interrupted = 1;
}

static bool stopped(struct run *run)
{
    if (files_interrupted && !run->stop) {
        report_problem(&run->report, NULL, "interrupted; run it again to complete the output");
        run->stop = true;
    }
    return run->stop;
}

/* ---- Names and paths ---- */

static void add_output_dir(const struct run *run, struct buf *out)
{
    if (run->set->output == NULL)
        return;
    buf_str(out, run->set->output);
    if (out->data[out->len - 1] != '/')
        buf_byte(out, '/');
}

/* A file beside the output directories, for messages. */
static const char *beside_path(struct run *run, const char *name)
{
    buf_clear(&run->path);
    add_output_dir(run, &run->path);
    buf_str(&run->path, name);
    return run->path.data;
}

/* Puts the names from the root to `node` into `out`, each with a slash before it. */
static void add_names(struct buf *out, const struct node *node)
{
    const struct node *step;
    size_t length = 0, at;

    for (step = node; step->parent != NULL; step = step->parent)
        length = mem_sum(length, strlen(step->name) + 1);
    buf_reserve(out, length);
    at = out->len += length;
    out->data[at] = '\0';
    for (step = node; step->parent != NULL; step = step->parent) {
        const size_t size = strlen(step->name);

        at -= size;
        memcpy(out->data + at, step->name, size);
        out->data[--at] = '/';
    }
}

static const char *output_path(struct run *run, const struct node *node)
{
    buf_clear(&run->path);
    add_output_dir(run, &run->path);
    buf_str(&run->path, publish_dir_name(run->kind));
    add_names(&run->path, node);
    return run->path.data;
}

static const char *source_text(struct run *run, const struct source_node *node)
{
    return source_path(&run->source, node, &run->other_path);
}

/* Says what happened to an entry of the output, if the user wants to know. */
static void detail(struct run *run, int level, const struct node *node, const char *what)
{
    if (run->report.verbosity >= level)
        report_detail(&run->report, level, output_path(run, node), "%s", what);
}

/* ---- State file ---- */

static void make_token(struct run *run)
{
    static const char hex[] = "0123456789abcdef";
    unsigned char bytes[TOKEN_LENGTH / 2];
    int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    size_t i;

    if (fd < 0 || file_read(fd, (char *)bytes, sizeof bytes) != (ssize_t)sizeof bytes) {
        /* The names only have to differ from those of other files, so this is good enough without a random source. */
        struct timespec now;
        uint64_t mix;

        clock_gettime(CLOCK_REALTIME, &now);
        mix = (uint64_t)now.tv_sec * 1000000007U ^ (uint64_t)now.tv_nsec << 20 ^ (uint64_t)getpid();
        for (i = 0; i < sizeof bytes; i++) {
            mix = mix * 6364136223846793005U + 1442695040888963407U;
            bytes[i] = (unsigned char)(mix >> 56);
        }
    }
    file_close(fd);
    for (i = 0; i < sizeof bytes; i++) {
        run->token[2 * i] = hex[bytes[i] >> 4];
        run->token[2 * i + 1] = hex[bytes[i] & 15];
    }
    run->token[TOKEN_LENGTH] = '\0';
}

static bool write_state(struct run *run, const struct buf *text)
{
    const char *failed = NULL;
    int fd = openat(run->output, NEW_STATE_FILE, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0666);

    if (fd < 0) {
        report_problem(&run->report, beside_path(run, NEW_STATE_FILE), "cannot be created: %s", strerror(errno));
        return false;
    }
    run->writing_state = true;
    if (!file_write(fd, text->data, text->len)) {
        failed = strerror(errno);
        close(fd);
    } else if (close(fd) != 0 || renameat(run->output, NEW_STATE_FILE, run->output, STATE_FILE) != 0) {
        failed = strerror(errno);
    }
    if (failed != NULL) {
        report_problem(&run->report, beside_path(run, STATE_FILE), "cannot be written: %s", failed);
        unlinkat(run->output, NEW_STATE_FILE, 0);
    }
    run->writing_state = false;
    return failed == NULL;
}

/* Replaces the state file. No change may follow if this fails. */
static bool save_state(struct run *run)
{
    struct buf text = {0};
    bool good;

    state_write(&run->state, &text);
    good = write_state(run, &text);
    buf_free(&text);
    if (!good)
        run->stop = true;
    return good;
}

/* Has to be called before anything is created. */
static bool announce(struct run *run)
{
    if (run->announced)
        return true;
    make_token(run);
    memcpy(run->state.token, run->token, sizeof run->token);
    run->announced = save_state(run);
    return run->announced;
}

/* Removes what is left of a state file that an earlier run could not complete. */
static bool remove_unfinished_state(struct run *run)
{
    static const char start[] = PROGRAM_NAME "-state ";
    const char *failed = NULL;
    char first[sizeof start - 1];
    struct stat st;
    bool ours = false;
    int fd = openat(run->output, NEW_STATE_FILE, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);

    if (fd < 0) {
        if (errno == ENOENT)
            return true;
        if (errno != ELOOP)
            failed = strerror(errno);
    } else if (fstat(fd, &st) != 0) {
        failed = strerror(errno);
    } else if (S_ISREG(st.st_mode)) {
        const ssize_t length = file_read(fd, first, sizeof first);

        if (length < 0)
            failed = strerror(errno);
        else
            ours = memcmp(first, start, (size_t)length) == 0;
    }
    file_close(fd);
    if (failed != NULL) {
        report_problem(&run->report, beside_path(run, NEW_STATE_FILE), "cannot be read: %s", failed);
        return false;
    }
    if (!ours) {
        report_problem(&run->report, beside_path(run, NEW_STATE_FILE),
                       "this name is needed, but the file was not made by this program; move it away");
        return false;
    }
    if (unlinkat(run->output, NEW_STATE_FILE, 0) != 0) {
        report_problem(&run->report, beside_path(run, NEW_STATE_FILE), "cannot be removed: %s", strerror(errno));
        return false;
    }
    return true;
}

static bool read_state(struct run *run)
{
    struct buf text = {0};
    struct stat st;
    const char *reason = NULL;
    bool good = true;
    int fd = openat(run->output, STATE_FILE, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY | O_CLOEXEC);

    if (fd < 0) {
        if (errno == ENOENT)
            return true;
        if (errno != ELOOP) {
            report_problem(&run->report, beside_path(run, STATE_FILE), "cannot be read: %s", strerror(errno));
            return false;
        }
        reason = "it is a symbolic link";
    } else if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
        reason = "it is not a regular file";
    } else if (!file_read_text(fd, &text)) {
        report_problem(&run->report, beside_path(run, STATE_FILE), "cannot be read: %s", strerror(errno));
        good = false;
    } else {
        reason = state_parse(&run->state, buf_text(&text), text.len);
    }
    file_close(fd);
    if (good && reason != NULL)
        report_note(&run->report, beside_path(run, STATE_FILE), "ignored; %s", reason);
    if (good && reason == NULL)
        run->saved = text;
    else
        buf_free(&text);
    return good;
}

/* ---- Temporary files ---- */

static char *temporary_name(struct run *run)
{
    struct buf name = {0};

    buf_str(&name, TEMPORARY_START);
    buf_str(&name, run->token);
    buf_byte(&name, '-');
    buf_unum(&name, ++run->temporary_count);
    buf_str(&name, TEMPORARY_END);
    return name.data;
}

static struct staged *add_staged(struct run *run, struct node *node)
{
    char *name = temporary_name(run);
    struct staged *item;

    run->staged = mem_grow(run->staged, run->staged_count, &run->staged_capacity, sizeof *run->staged);
    item = &run->staged[run->staged_count];
    memset(item, 0, sizeof *item);
    item->node = node;
    item->name = name;
    run->staged_count++;
    return item;
}

/* Ends the announcement for a new directory and the new directories inside of it. */
static void settle_new_dirs(struct run *run, struct node *top, bool exists)
{
    struct node *node;

    free(top->temporary);
    top->temporary = NULL;
    for (node = top; node != NULL; node = node_next(node, top)) {
        if (node->next == DIRECTORY && exists) {
            node->have = DIRECTORY;
            node->have_stamp = node->next_stamp;
            run->counts.dirs++;
            detail(run, 1, node, "created");
        }
        if (!exists)
            node->want = NOTHING;
        node->next = NOTHING;
        node->doubtful = false;
    }
}

static void clear_doubts(struct node *top)
{
    struct node *node;

    for (node = top; node != NULL; node = node_next(node, top)) {
        node->next = NOTHING;
        node->doubtful = false;
    }
}

/* Removes a temporary file, or a directory with the directories in it. `dir` is where `node` belongs. */
static void remove_leftover(struct run *run, int dir, const struct node *node, const char *name, bool is_dir)
{
    if (dir >= 0 && (is_dir ? dir_remove_hollow(dir, name) : unlinkat(dir, name, 0) == 0 || errno == ENOENT))
        return;
    report_problem(&run->report, output_path(run, node->parent),
                   "a temporary file in there cannot be removed: %s; the next run tries again", strerror(errno));
    run->leftovers = true;
}

/* Removes the temporary file or directory of an item. The item stays in the list. */
static void remove_temporary(struct run *run, struct staged *item)
{
    struct node *node = item->node;
    const bool is_dir = node->temporary != NULL;

    if (item->name == NULL)
        return;
    remove_leftover(run, walker_dir(&run->walker, node->parent), node, item->name, is_dir);
    if (is_dir)
        settle_new_dirs(run, node, false);
    else
        clear_doubts(node);
    free(item->name);
    item->name = NULL;
}

static void drop_last_staged(struct run *run)
{
    remove_temporary(run, &run->staged[run->staged_count - 1]);
    run->staged_count--;
}

static void discard_staged(struct run *run)
{
    while (run->staged_count > 0)
        drop_last_staged(run);
    run->staged_bytes = 0;
}

/* What was private in the source stays private, and programs stay programs. The system takes the umask away. */
static mode_t file_mode(mode_t source)
{
    return (source & 0777) | 0600;
}

static mode_t directory_mode(mode_t source)
{
    return (source & 0777) | 0700;
}

/* Creates a temporary file in the directory where the final one belongs. Returns -1 with errno set. */
static int create_staged(struct run *run, struct node *node, mode_t mode)
{
    struct staged *item = add_staged(run, node);
    int dir = walker_dir(&run->walker, node->parent);
    int fd = -1;

    if (dir >= 0)
        fd = openat(dir, item->name, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, mode);
    if (fd < 0) {
        const int error = errno;

        free(item->name);
        item->name = NULL;
        run->staged_count--;
        errno = error;
    }
    return fd;
}

/* ---- Removing ---- */

/* Removes what the program made under a name, with everything below it. False if something is still there. */
static bool remove_owned(struct run *run, struct node *top)
{
    struct node *node;

    for (node = node_deepest(top); node != NULL; node = node_next_up(node, top)) {
        int dir;

        node->doubtful = false;
        if (node->have == NOTHING)
            continue;
        walker_forget(&run->walker, node);
        dir = walker_dir(&run->walker, node->parent);
        if (dir < 0 ||
            (unlinkat(dir, node->name, node->have == DIRECTORY ? AT_REMOVEDIR : 0) != 0 && errno != ENOENT)) {
            /* A directory may hold files of the user; they and the directory stay. */
            if (dir < 0 || node->have != DIRECTORY || (errno != ENOTEMPTY && errno != EEXIST))
                report_problem(&run->report, output_path(run, node), "cannot be removed: %s", strerror(errno));
            continue;
        }
        node->have = NOTHING;
        run->counts.removed++;
        detail(run, 1, node, "removed");
    }
    return top->have == NOTHING;
}

/* ---- Giving files their final names ---- */

static void mark_doubtful(struct node *top)
{
    struct node *node;

    for (node = top; node != NULL; node = node_next(node, top))
        if (node->have != NOTHING)
            node->doubtful = true;
}

/* Moves one item to its place. Returns false with errno set; EEXIST means that something foreign is there. */
static bool move_to_place(struct run *run, struct staged *item)
{
    struct node *node = item->node;
    struct stat st;
    int dir;

    if (node->have == DIRECTORY && !remove_owned(run, node)) {
        errno = EEXIST;
        return false;
    }
    dir = walker_dir(&run->walker, node->parent);
    if (dir < 0)
        return false;
    if (item->thing == DIRECTORY) {
        if (node->have != NOTHING && unlinkat(dir, node->name, 0) != 0 && errno != ENOENT)
            return false;
        node->have = NOTHING;
    }
    if (node->have == NOTHING) {
        /* linkat() never replaces anything, not even a file that appeared a moment ago. */
        if (item->thing != DIRECTORY) {
            if (linkat(dir, item->name, dir, node->name, 0) == 0) {
                remove_leftover(run, dir, node, item->name, false);
                return true;
            }
            if (errno == EEXIST)
                return false;
        }
        /* Directories and file systems without hard links have to do with a check. */
        if (fstatat(dir, node->name, &st, AT_SYMLINK_NOFOLLOW) == 0) {
            errno = EEXIST;
            return false;
        }
    }
    return renameat(dir, item->name, dir, node->name) == 0;
}

/*
 * An entry cannot be read or written. What an earlier run has published under its name stays as it is and stays
 * listed; if there is nothing, the entry is left out. Returns whether something stays.
 */
static bool fall_back(struct run *run, struct node *node)
{
    if (node->have == COPY || node->have == DIRECTORY) {
        node->want = node->have;
        node->keep = true;
        return true;
    }
    /* The page that the source wanted to provide is not there, so one is generated. */
    node->want = strcmp(node->name, page_file_name(run->kind)) == 0 ? PAGE : NOTHING;
    node->source = NULL;
    return false;
}

/* The same for a page that cannot be replaced. Whatever it links to has to stay, too; see remove_rest(). */
static bool keep_page(struct node *page)
{
    page->keep = page->have == PAGE || page->have == COPY;
    return page->keep;
}

static void place(struct run *run, struct staged *item)
{
    struct node *node = item->node;
    const bool existed = node->have != NOTHING;
    struct stat st;
    bool kept;
    int dir;

    if (!move_to_place(run, item)) {
        const int error = errno;

        remove_temporary(run, item);
        if (error == EEXIST) {
            report_problem(&run->report, output_path(run, node),
                           "left out; the output holds something of this name that this program did not make; move it away");
            node->foreign = item->thing != DIRECTORY;
            kept = false;
        } else {
            kept = item->thing == PAGE ? keep_page(node) : fall_back(run, node);
            report_problem(&run->report, output_path(run, node), "cannot get its name: %s; %s", strerror(error),
                           kept ? KEPT : LEFT_OUT);
        }
        if (!kept && (error == EEXIST || item->thing == PAGE)) {
            node->want = NOTHING;
            node->source = NULL;
        }
        run->page_lost = run->page_lost || (item->thing == PAGE && !kept && !node->foreign);
        return;
    }
    free(item->name);
    item->name = NULL;
    if (item->thing == DIRECTORY) {
        settle_new_dirs(run, node, true);
        return;
    }
    detail(run, 1, node, existed ? "updated" : "created");
    node->have = item->thing;
    node->next = NOTHING;
    node->doubtful = false;
    /* Taken again, because giving the file its name changed the time of its last change. */
    dir = walker_dir(&run->walker, node->parent);
    node->have_stamp = dir >= 0 && fstatat(dir, node->name, &st, AT_SYMLINK_NOFOLLOW) == 0 ? stamp_of(&st) : item->stamp;
    node->source_stamp = item->source_stamp;
    node->source_known = item->thing == COPY;
    node->recent = item->recent;
    node->binary = item->binary;
    if (item->thing == COPY)
        run->counts.copied++;
    else
        run->counts.pages++;
}

static void finish_group(struct run *run)
{
    size_t i;

    if (run->staged_count == 0)
        return;
    if (run->stop) {
        discard_staged(run);
        return;
    }
    for (i = 0; i < run->staged_count; i++) {
        struct staged *item = &run->staged[i];

        if (item->thing == DIRECTORY)
            continue; /* announced when it was made */
        if (item->node->have == DIRECTORY)
            mark_doubtful(item->node);
        item->node->next = item->thing;
        item->node->next_stamp = item->stamp;
        item->node->doubtful = true;
    }
    if (!save_state(run)) {
        discard_staged(run);
        return;
    }
    for (i = 0; i < run->staged_count; i++)
        place(run, &run->staged[i]);
    run->staged_count = 0;
    run->staged_bytes = 0;
}

static void finish_full_group(struct run *run)
{
    if (run->staged_count >= run->staged_limit || run->staged_bytes >= GROUP_BYTES)
        finish_group(run);
}

/* ---- Plan: what belongs into the output, and what is there ---- */

static const void *parent_of(const void *node)
{
    return ((const struct node *)node)->parent;
}

static int open_node(void *context, int parent, const void *item)
{
    const struct node *node = item;

    (void)context;
    return dir_open(parent, node->temporary != NULL ? node->temporary : node->name, false);
}

static struct node *find_child(const struct node *dir, const char *name)
{
    size_t low = 0, high = dir->child_count;

    while (low < high) {
        const size_t middle = low + (high - low) / 2;
        const int order = strcmp(name, dir->children[middle]->name);

        if (order == 0)
            return dir->children[middle];
        if (order < 0)
            high = middle;
        else
            low = middle + 1;
    }
    return NULL;
}

/* Brings the names of the source, the names of earlier runs and the page file together in one sorted list. */
static void merge_children(struct run *run, struct node *dir)
{
    const struct source_node *source = dir->source;
    const char *page_name = page_file_name(run->kind);
    struct node **old = dir->children, **merged;
    const size_t old_count = dir->child_count;
    size_t at_old = 0, at_source = 0, count = 0;
    bool page_done = false;

    merged = mem_resize(NULL, mem_sum(mem_sum(old_count, source->child_count), 1), sizeof(struct node *));
    while (at_old < old_count || at_source < source->child_count || !page_done) {
        struct source_node *next_source = at_source < source->child_count ? source->children[at_source] : NULL;
        const char *name = page_done ? NULL : page_name;
        struct node *node;

        if (at_old < old_count && (name == NULL || strcmp(old[at_old]->name, name) < 0))
            name = old[at_old]->name;
        if (next_source != NULL && (name == NULL || strcmp(next_source->name, name) < 0))
            name = next_source->name;
        if (at_old < old_count && strcmp(old[at_old]->name, name) == 0)
            node = old[at_old++];
        else
            node = node_new(dir, name, strlen(name));
        if (!page_done && strcmp(page_name, node->name) == 0) {
            node->want = PAGE;
            page_done = true;
        }
        if (next_source != NULL && strcmp(next_source->name, node->name) == 0) {
            at_source++;
            if (!next_source->is_dir) {
                node->want = COPY;
                node->source = next_source;
            } else if (node->want == PAGE) {
                report_problem(&run->report, source_text(run, next_source),
                               "left out; %s/ needs this name for its page, so rename the directory",
                               publish_dir_name(run->kind));
            } else {
                node->want = DIRECTORY;
                node->source = next_source;
            }
        }
        node->index = count;
        merged[count++] = node;
    }
    dir->children = merged;
    dir->child_count = count;
    free(old);
}

/* Compares what the state says about a name with what is there. */
static void check_node(struct run *run, struct node *node)
{
    struct stat st;
    bool exists = false, ours;

    if (node->parent->have == DIRECTORY) {
        int dir = walker_dir(&run->walker, node->parent);

        exists = dir >= 0 && fstatat(dir, node->name, &st, AT_SYMLINK_NOFOLLOW) == 0;
        if (!exists && errno != ENOENT) {
            report_problem(&run->report, output_path(run, node), "left out; the output cannot be examined: %s",
                           strerror(errno));
            node->want = NOTHING;
            node->keep = true;
            return;
        }
    }
    if (!exists) {
        node->have = NOTHING;
        return;
    }
    if (node->have == DIRECTORY)
        ours = S_ISDIR(st.st_mode);
    else
        ours = node->have != NOTHING && S_ISREG(st.st_mode);
    if (ours) {
        const struct stamp now = stamp_of(&st);

        if (node->have != DIRECTORY && !same_stamp(&now, &node->have_stamp)) {
            if (node->want == NOTHING && (now.size != node->have_stamp.size || now.modified != node->have_stamp.modified ||
                                          now.modified_ns != node->have_stamp.modified_ns)) {
                report_problem(&run->report, output_path(run, node),
                               "no longer needed, but not removed, because it was changed by someone else");
                node->have = NOTHING;
                return;
            }
            node->source_known = false;
        }
        node->have_stamp = now;
        return;
    }
    node->have = NOTHING;
    if (node->want == NOTHING)
        return;
    if (S_ISLNK(st.st_mode))
        report_problem(&run->report, output_path(run, node),
                       "left out; there is a symbolic link of this name in the output, and nothing is written through "
                       "it; remove the link");
    else
        report_problem(&run->report, output_path(run, node),
                       "left out; the output holds something of this name that this program did not make; move it away");
    node->foreign = S_ISREG(st.st_mode);
    node->want = NOTHING;
    node->source = NULL;
}

static void plan_tree(struct run *run)
{
    struct node *node = run->root;
    size_t count = 0;

    while (node != NULL && !stopped(run)) {
        count++;
        if (node != run->root)
            check_node(run, node);
        if (node->source != NULL && node->source->trouble != NULL && !node->keep &&
            (node->source->is_dir || node->source->unknown)) {
            struct source_node *source = node->source;

            if (fall_back(run, node))
                source->copy_kept = true;
        }
        if (node->have == DIRECTORY && !node->keep && walker_dir(&run->walker, node) < 0) {
            report_problem(&run->report, output_path(run, node), "left as it is; it cannot be opened: %s",
                           strerror(errno));
            node->keep = true;
        }
        if (node->keep) {
            node = node_skip(node, run->root);
            continue;
        }
        if (node->want == DIRECTORY)
            merge_children(run, node);
        node = node_next(node, run->root);
    }
    run->staged_limit = count / 16 > GROUP_FILES ? count / 16 : GROUP_FILES;
}

/* ---- Directories ---- */

/*
 * A new directory is made under a temporary name together with all new directories inside of it, so a single rename
 * is enough however deep they are.
 */
static void make_dirs(struct run *run)
{
    struct node *node = run->root;

    while (node != NULL && !stopped(run)) {
        const bool is_first = node->parent != NULL && node->parent->have == DIRECTORY;
        const char *name;
        struct stat st;
        bool made;
        int dir;

        if (node->keep || node->want != DIRECTORY || node->have == DIRECTORY) {
            node = node->keep || node->want != DIRECTORY ? node_skip(node, run->root) : node_next(node, run->root);
            continue;
        }
        if (!announce(run))
            return;
        name = node->name;
        if (is_first) {
            name = add_staged(run, node)->name;
            node->temporary = mem_copy(name, strlen(name));
        }
        dir = walker_dir(&run->walker, node->parent);
        made = dir >= 0 && mkdirat(dir, name, directory_mode(node->source->mode)) == 0;
        if (!made || fstatat(dir, name, &st, AT_SYMLINK_NOFOLLOW) != 0) {
            const int error = errno;

            if (is_first) {
                drop_last_staged(run);
            } else {
                if (made)
                    remove_leftover(run, dir, node, name, true);
                settle_new_dirs(run, node, false);
            }
            report_problem(&run->report, output_path(run, node), "cannot be created: %s; %s", strerror(error),
                           fall_back(run, node) ? KEPT : LEFT_OUT);
            node = node_skip(node, run->root);
            continue;
        }
        if (is_first)
            run->staged[run->staged_count - 1].thing = DIRECTORY;
        node->next = DIRECTORY;
        node->next_stamp = stamp_of(&st);
        node->doubtful = true;
        node = node_next(node, run->root);
    }
    finish_group(run);
}

/* ---- Files ---- */

static bool is_recent(const struct run *run, const struct stamp *stamp)
{
    return stamp->changed + TIME_STEP >= (int64_t)run->started;
}

/* Compares a source file with its copy. Any doubt counts as a difference. */
static bool same_content(struct run *run, const struct node *node)
{
    const size_t half = BLOCK_SIZE / 2;
    struct stat st;
    bool same = false;
    int dir = walker_dir(&run->walker, node->parent);
    int copy = dir < 0 ? -1 : openat(dir, node->name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    int original = copy < 0 ? -1 : source_open(&run->source, node->source, &st);

    while (original >= 0 && !stopped(run)) {
        const ssize_t b = file_read(copy, run->block + half, half);
        /* One byte more shows that the original is longer. Reading all of a file that grows could take for ever. */
        const ssize_t a = b < 0 ? -1 : file_read(original, run->block, (size_t)b < half ? (size_t)b + 1 : half);

        if (a < 0 || a != b || memcmp(run->block, run->block + half, (size_t)a) != 0)
            break;
        if ((size_t)a < half) {
            same = true;
            break;
        }
    }
    file_close(original);
    file_close(copy);
    return same;
}

static bool is_current(struct run *run, struct node *node)
{
    if (run->set->force || node->have != COPY || !node->source_known ||
        !same_stamp(&node->source_stamp, &node->source->stamp))
        return false;
    /* The source may have been changed again within one step of the clock, which leaves no trace in the times. */
    return !node->recent || same_content(run, node);
}

enum copy_result { COPY_DONE, COPY_SOURCE_CHANGED, COPY_CANNOT_READ, COPY_CANNOT_WRITE };

static enum copy_result copy_content(struct run *run, int from, int to, const struct stat *before, struct staged *item)
{
    struct timespec times[2];
    struct stat st;
    int64_t left = before->st_size; /* -1 if the file is longer than its size says, as files in /proc are */
    bool first = true;

    item->source_stamp = stamp_of(before);
    for (;;) {
        const ssize_t length = file_read(from, run->block, BLOCK_SIZE);

        if (length < 0)
            return COPY_CANNOT_READ;
        if (left >= length) {
            left -= length;
        } else if (left >= 0) {
            /* This is checked here and not only at the end, because the end of a file that grows may never come. */
            if (fstat(from, &st) != 0)
                return COPY_CANNOT_READ;
            item->stamp = stamp_of(&st);
            if (!same_stamp(&item->source_stamp, &item->stamp))
                return COPY_SOURCE_CHANGED;
            left = -1;
        }
        if (first) {
            const size_t sniffed = (size_t)length < SNIFF_SIZE ? (size_t)length : SNIFF_SIZE;

            item->binary = text_is_binary(run->block, sniffed, (size_t)length > sniffed);
            first = false;
        }
        if (!file_write(to, run->block, (size_t)length))
            return COPY_CANNOT_WRITE;
        if ((size_t)length < BLOCK_SIZE)
            break;
        if (files_interrupted) {
            errno = EINTR;
            return COPY_CANNOT_READ;
        }
    }
    if (fstat(from, &st) != 0)
        return COPY_CANNOT_READ;
    item->stamp = stamp_of(&st);
    if (!same_stamp(&item->source_stamp, &item->stamp))
        return COPY_SOURCE_CHANGED;
    item->recent = is_recent(run, &item->source_stamp);
    times[0].tv_sec = 0;
    times[0].tv_nsec = UTIME_OMIT;
    times[1] = MODIFIED_TIME(before);
    if (futimens(to, times) != 0 || fstat(to, &st) != 0)
        return COPY_CANNOT_WRITE;
    item->stamp = stamp_of(&st);
    return COPY_DONE;
}

static void copy_file(struct run *run, struct node *node)
{
    enum copy_result result = COPY_SOURCE_CHANGED;
    struct source_node *source = node->source;
    int attempt, error = 0;
    bool kept;

    if (!announce(run))
        return;
    for (attempt = 0; attempt < COPY_ATTEMPTS && result == COPY_SOURCE_CHANGED; attempt++) {
        struct stat before;
        int from = source_open(&run->source, source, &before), to;

        if (from < 0) {
            error = errno;
            result = COPY_CANNOT_READ;
            break;
        }
        to = create_staged(run, node, file_mode(before.st_mode));
        if (to < 0) {
            error = errno;
            result = COPY_CANNOT_WRITE;
        } else {
            struct staged *item = &run->staged[run->staged_count - 1];

            result = copy_content(run, from, to, &before, item);
            error = errno;
            if (close(to) != 0 && result == COPY_DONE) {
                error = errno;
                result = COPY_CANNOT_WRITE;
            }
            if (result == COPY_DONE) {
                item->thing = COPY;
                run->staged_bytes += item->stamp.size;
            } else {
                drop_last_staged(run);
            }
        }
        file_close(from);
    }
    if (result == COPY_DONE || stopped(run))
        return;
    kept = fall_back(run, node);
    if (result == COPY_CANNOT_WRITE) {
        report_problem(&run->report, output_path(run, node), "cannot be written: %s; %s", strerror(error),
                       kept ? KEPT : LEFT_OUT);
    } else {
        source_set_trouble(source, result == COPY_CANNOT_READ ? strerror(error) : "it changes all the time");
        source->copy_kept = source->copy_kept || kept;
    }
}

static void copy_files(struct run *run)
{
    struct node *node = run->root;

    while (node != NULL && !stopped(run)) {
        if (node->want == COPY && !node->keep) {
            if (is_current(run, node)) {
                run->counts.unchanged++;
                detail(run, 2, node, "unchanged");
            } else {
                copy_file(run, node);
                finish_full_group(run);
            }
        }
        node = node->keep ? node_skip(node, run->root) : node_next(node, run->root);
    }
    finish_group(run);
}

/* ---- Pages ---- */

/* A page file is there, whoever made it, so links to the directory work. */
static bool has_page(const struct run *run, const struct node *dir)
{
    const struct node *page = find_child(dir, page_file_name(run->kind));

    return page != NULL && (page->have == COPY || page->have == PAGE || page->next == PAGE || page->foreign);
}

static bool ends_in_backslash(const char *name)
{
    return name[strlen(name) - 1] == '\\';
}

/* Tells whether a menu line can lead to an entry. */
static bool fits_menu(struct run *run, const char *dir_path, const struct node *node)
{
    const char *path = source_text(run, node->source), *reason;

    if (!text_fits_menu(dir_path, strlen(dir_path))) {
        if (!run->pages_again)
            report_detail(&run->report, 1, path, "not listed, like everything else in this directory");
        return false;
    }
    if (!text_fits_menu(node->name, strlen(node->name)))
        reason = "a menu line cannot hold a tab, line feed or carriage return";
    else if (node->want == COPY && ends_in_backslash(node->name))
        reason = "a selector cannot end in a backslash";
    else
        return true;
    if (!run->pages_again)
        report_problem(&run->report, path, "copied, but not listed in the Gopher menu, because %s; rename it", reason);
    return false;
}

static void add_entry(struct run *run, size_t index, const struct node *node)
{
    struct page_entry *entry;

    run->entries = mem_grow(run->entries, index, &run->entry_capacity, sizeof *run->entries);
    entry = &run->entries[index];
    memset(entry, 0, sizeof *entry);
    entry->name = node->name;
    entry->is_dir = node->want == DIRECTORY;
    if (entry->is_dir) {
        /* The directory of an earlier run can stand in for something that is no directory any more. */
        entry->modified = (time_t)(node->source->is_dir ? node->source->stamp : node->have_stamp).modified;
        return;
    }
    entry->size = (uint64_t)node->have_stamp.size;
    entry->modified = (time_t)(node->source_known ? node->source_stamp.modified : node->have_stamp.modified);
    entry->type = text_item_type(node->name);
    if (entry->type == '\0')
        entry->type = node->binary ? '9' : '0';
}

static void render_page(struct run *run, const struct node *dir, struct buf *out)
{
    struct page page;
    struct buf path = {0};
    int pass;

    memset(&page, 0, sizeof page);
    add_names(&path, dir);
    buf_byte(&path, '/');
    for (pass = 0; pass < 2; pass++) {
        const enum thing wanted = pass == 0 ? DIRECTORY : COPY;
        size_t i, count = 0;

        for (i = 0; i < dir->child_count; i++) {
            const struct node *node = dir->children[i];

            if (node->want != wanted || node->have != wanted || (wanted == DIRECTORY && !has_page(run, node)) ||
                (run->kind == KIND_GOPHER && !fits_menu(run, path.data, node)))
                continue;
            add_entry(run, page.dir_count + count, node);
            count++;
        }
        if (pass == 0)
            page.dir_count = count;
        else
            page.file_count = count;
    }
    page.entries = run->entries;
    page.title = run->set->title;
    page.path = path.data;
    page.host = run->set->host;
    page.port = run->set->port;
    template_render(run->templates[run->kind], &page, out);
    buf_free(&path);
}

static bool file_holds(struct run *run, const struct node *node, const struct buf *text)
{
    struct stat st;
    size_t done = 0;
    bool same = false;
    int dir = walker_dir(&run->walker, node->parent);
    int fd = dir < 0 ? -1 : openat(dir, node->name, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);

    if (fd < 0)
        return false;
    if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && (uint64_t)st.st_size == (uint64_t)text->len) {
        for (;;) {
            const ssize_t length = file_read(fd, run->block, BLOCK_SIZE);

            if (length < 0 || (size_t)length > text->len - done ||
                memcmp(run->block, buf_text(text) + done, (size_t)length) != 0)
                break;
            done += (size_t)length;
            if ((size_t)length < BLOCK_SIZE) {
                same = done == text->len;
                break;
            }
        }
    }
    file_close(fd);
    return same;
}

static void write_page(struct run *run, struct node *dir, struct node *page)
{
    struct buf text = {0};
    struct stat st;
    int fd, error = 0;

    page->keep = false;
    render_page(run, dir, &text);
    if (!run->set->force && page->have != NOTHING && page->have != DIRECTORY && file_holds(run, page, &text)) {
        page->have = PAGE;
        run->counts.unchanged++;
        detail(run, 2, page, "unchanged");
        buf_free(&text);
        return;
    }
    if (!announce(run)) {
        buf_free(&text);
        return;
    }
    fd = create_staged(run, page, 0666);
    if (fd < 0) {
        error = errno;
    } else {
        struct staged *item = &run->staged[run->staged_count - 1];
        bool good = file_write(fd, buf_text(&text), text.len) && fstat(fd, &st) == 0;

        error = errno;
        if (close(fd) != 0 && good) {
            error = errno;
            good = false;
        }
        if (good) {
            item->thing = PAGE;
            item->stamp = stamp_of(&st);
            run->staged_bytes += item->stamp.size;
            /* Seen by has_page(); the announcement is made with the group. */
            page->next = PAGE;
            error = 0;
        } else {
            drop_last_staged(run);
        }
    }
    buf_free(&text);
    if (error != 0 && !stopped(run)) {
        const bool kept = keep_page(page);

        report_problem(&run->report, output_path(run, page), "cannot be written: %s; %s", strerror(error),
                       kept ? KEPT : "the directory has no page and is not listed");
        if (!kept)
            page->want = NOTHING;
    }
}

static void write_pages(struct run *run)
{
    struct node *dir = node_deepest(run->root);

    run->page_lost = false;
    for (; dir != NULL && !stopped(run); dir = node_next_up(dir, run->root)) {
        struct node *page;

        if (dir->want != DIRECTORY || dir->have != DIRECTORY || dir->keep)
            continue;
        page = find_child(dir, page_file_name(run->kind));
        if (page->want == PAGE) {
            write_page(run, dir, page);
            finish_full_group(run);
        } else if (page->want == COPY && !run->pages_again) {
            report_note(&run->report, source_text(run, page->source), "used as the page of its directory in %s/",
                        publish_dir_name(run->kind));
        }
    }
    finish_group(run);
}

/* ---- What is no longer needed ---- */

static bool stop_at_first(void *context, const char *name)
{
    (void)name;
    *(bool *)context = true;
    return false;
}

/* True if at least one thing below `top` can go. Directories that hold only files of the user cannot. */
static bool is_removable(struct run *run, struct node *top)
{
    struct node *node;

    for (node = top; node != NULL; node = node_next(node, top)) {
        bool found = false;
        size_t i;
        int dir;

        if (node->have == COPY || node->have == PAGE)
            return true;
        if (node->have != DIRECTORY)
            continue;
        for (i = 0; i < node->child_count && !found; i++)
            found = node->children[i]->have != NOTHING;
        if (found)
            continue;
        dir = walker_dir(&run->walker, node);
        if (dir < 0 || !dir_list(dir, stop_at_first, &found) || !found)
            return true;
    }
    return false;
}

static void remove_rest(struct run *run)
{
    struct node **list = NULL;
    size_t count = 0, capacity = 0, i;
    struct node *node = run->root;

    while (node != NULL && !stopped(run)) {
        if (!node->keep && node->want == NOTHING && node->have != NOTHING) {
            if (!find_child(node->parent, page_file_name(run->kind))->keep && is_removable(run, node)) {
                list = mem_grow(list, count, &capacity, sizeof(struct node *));
                list[count++] = node;
            }
            node = node_skip(node, run->root);
        } else {
            node = node->keep ? node_skip(node, run->root) : node_next(node, run->root);
        }
    }
    if (count > 0 && !run->stop && announce(run)) {
        for (i = 0; i < count; i++)
            mark_doubtful(list[i]);
        if (save_state(run)) {
            for (i = 0; i < count; i++) {
                if (stopped(run))
                    clear_doubts(list[i]);
                else
                    remove_owned(run, list[i]);
            }
        } else {
            for (i = 0; i < count; i++)
                clear_doubts(list[i]);
        }
    }
    free(list);
}

/* ---- After a run that was killed ---- */

struct names {
    char **list;
    size_t count, capacity;
    const char *token;
};

static bool collect_temporary(void *context, const char *name)
{
    struct names *names = context;
    const size_t start = strlen(TEMPORARY_START), length = strlen(name), end = strlen(TEMPORARY_END);

    if (length > start + TOKEN_LENGTH + 1 + end && memcmp(name, TEMPORARY_START, start) == 0 &&
        memcmp(name + start, names->token, TOKEN_LENGTH) == 0 && name[start + TOKEN_LENGTH] == '-' &&
        strcmp(name + length - end, TEMPORARY_END) == 0) {
        names->list = mem_grow(names->list, names->count, &names->capacity, sizeof *names->list);
        names->list[names->count++] = mem_copy(name, length);
    }
    return true;
}

static bool remove_temporaries(struct run *run, const struct node *node, int dir)
{
    struct names names = {NULL, 0, 0, NULL};
    bool good;
    size_t i;

    names.token = run->state.token;
    good = dir_list(dir, collect_temporary, &names);
    for (i = 0; i < names.count; i++) {
        struct stat st;

        if (good && fstatat(dir, names.list[i], &st, AT_SYMLINK_NOFOLLOW) == 0)
            good = S_ISDIR(st.st_mode) ? dir_remove_hollow(dir, names.list[i]) : unlinkat(dir, names.list[i], 0) == 0;
        free(names.list[i]);
    }
    free(names.list);
    if (!good)
        report_problem(&run->report, output_path(run, node), "cannot remove the temporary files of an earlier run: %s",
                       strerror(errno));
    return good;
}

static bool matches(const struct stat *st, enum thing thing, const struct stamp *stamp)
{
    const struct stamp now = stamp_of(st);

    if (thing == NOTHING || (thing == DIRECTORY) != S_ISDIR(st->st_mode) || now.ino != stamp->ino)
        return false;
    return thing == DIRECTORY || (now.size == stamp->size && now.modified == stamp->modified &&
                                  now.modified_ns == stamp->modified_ns);
}

static void drop_children(struct node *node)
{
    while (node->child_count > 0)
        node_free(node->children[--node->child_count]);
}

/* Finds out which side of an announced change is on the disk. */
static void settle_node(struct node *node, int dir)
{
    const bool announced = node->doubtful;
    struct stat st;

    if (!announced)
        return;
    node->doubtful = false;
    node->source_known = false;
    if (fstatat(dir, node->name, &st, AT_SYMLINK_NOFOLLOW) != 0)
        node->have = NOTHING;
    else if (matches(&st, node->next, &node->next_stamp))
        node->have = node->next;
    else if (!matches(&st, node->have, &node->have_stamp))
        node->have = NOTHING;
    if (node->have != NOTHING)
        node->have_stamp = stamp_of(&st);
    node->next = NOTHING;
    if (node->have != DIRECTORY)
        drop_children(node);
}

static bool recover_tree(struct run *run)
{
    struct node *node = run->root;

    while (node != NULL) {
        int dir;

        if (node != run->root) {
            dir = walker_dir(&run->walker, node->parent);
            if (dir < 0) {
                report_problem(&run->report, output_path(run, node->parent), "cannot be opened: %s", strerror(errno));
                return false;
            }
            settle_node(node, dir);
        }
        if (node->have == DIRECTORY) {
            dir = walker_dir(&run->walker, node);
            if (dir < 0 && (errno == ENOENT || errno == ENOTDIR || errno == ELOOP)) {
                /* Someone has removed or replaced it, and with it everything that was made in it. */
                node->have = NOTHING;
                drop_children(node);
                node = node_skip(node, run->root);
                continue;
            }
            if (dir < 0) {
                report_problem(&run->report, output_path(run, node), "cannot be opened: %s", strerror(errno));
                return false;
            }
            if (!remove_temporaries(run, node, dir))
                return false;
        }
        node = node_next(node, run->root);
    }
    return true;
}

/* ---- Trees ---- */

static bool open_tree(struct run *run, enum kind kind)
{
    const char *name = publish_dir_name(kind);
    int dir = dir_open(run->output, name, false);

    run->kind = kind;
    run->root = run->state.trees[kind];
    if (dir < 0)
        return false;
    walker_init(&run->walker, dir, run->root, parent_of, open_node, NULL);
    return true;
}

static void close_tree(struct run *run)
{
    discard_staged(run);
    file_close(run->walker.root);
    walker_free(&run->walker);
    run->root = NULL;
}

static bool recover(struct run *run)
{
    int kind;

    if (run->state.token[0] == '\0')
        return true;
    report_detail(&run->report, 1, beside_path(run, STATE_FILE), "the last run did not come to its end; cleaning up");
    for (kind = 0; kind < KIND_COUNT; kind++) {
        bool good;

        if (run->state.trees[kind] == NULL)
            continue;
        if (!open_tree(run, (enum kind)kind)) {
            if (errno == ENOENT) {
                drop_children(run->root);
                continue;
            }
            report_problem(&run->report, beside_path(run, publish_dir_name((enum kind)kind)), "cannot be opened: %s",
                           strerror(errno));
            return false;
        }
        good = recover_tree(run);
        close_tree(run);
        if (!good)
            return false;
    }
    return true;
}

static void publish_tree(struct run *run, enum kind kind)
{
    const char *name = publish_dir_name(kind);

    if (stopped(run))
        return;
    if (!open_tree(run, kind)) {
        if (errno == ENOENT) {
            if (!announce(run))
                return;
            if (mkdirat(run->output, name, 0777) == 0)
                report_detail(&run->report, 1, beside_path(run, name), "created");
        }
        if (!open_tree(run, kind)) {
            report_problem(&run->report, beside_path(run, name), "cannot be created: %s", strerror(errno));
            run->stop = true;
            return;
        }
    }
    memset(&run->counts, 0, sizeof run->counts);
    run->root->want = DIRECTORY;
    run->root->source = run->source.root;
    plan_tree(run);
    make_dirs(run);
    copy_files(run);
    run->pages_again = false;
    write_pages(run);
    /* The pages above a lost one must not link to it. Each round loses at least one more, so there is an end. */
    run->pages_again = true;
    while (run->page_lost && !stopped(run))
        write_pages(run);
    remove_rest(run);
    close_tree(run);
    report_detail(&run->report, 1, beside_path(run, name),
                  "files copied: %lu, pages written: %lu, directories created: %lu, removed: %lu, unchanged: %lu",
                  run->counts.copied, run->counts.pages, run->counts.dirs, run->counts.removed, run->counts.unchanged);
}

/* ---- The whole run ---- */

static bool read_templates(struct run *run)
{
    bool good = true;
    int kind;

    for (kind = 0; kind < KIND_COUNT; kind++) {
        const char *path = run->set->template_file[kind];
        struct template_error error;
        struct buf text = {0};
        bool readable = true;

        if (!run->set->make[kind] && path == NULL)
            continue;
        memset(&error, 0, sizeof error);
        if (path == NULL) {
            buf_str(&text, template_builtin((enum kind)kind));
        } else {
            int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOCTTY);

            readable = fd >= 0 && file_read_text(fd, &text);
            if (!readable)
                report_problem(&run->report, path, "the template cannot be read: %s", strerror(errno));
            file_close(fd);
        }
        if (readable) {
            run->templates[kind] = template_parse((enum kind)kind, buf_text(&text), text.len, &error);
            if (run->templates[kind] == NULL) {
                struct buf place = {0};

                buf_str(&place, path);
                buf_byte(&place, ':');
                buf_unum(&place, error.line);
                buf_byte(&place, ':');
                buf_unum(&place, error.column);
                report_problem(&run->report, place.data, "%s", buf_text(&error.reason));
                buf_free(&place);
            }
        }
        good = good && run->templates[kind] != NULL;
        buf_free(&error.reason);
        buf_free(&text);
    }
    return good;
}

static bool open_output(struct run *run)
{
    const char *path = run->set->output != NULL ? run->set->output : ".";

    run->output = open(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (run->output < 0 && errno == ENOENT) {
        if (mkdir(path, 0777) != 0) {
            report_problem(&run->report, path, "the output directory cannot be created: %s", strerror(errno));
            return false;
        }
        report_detail(&run->report, 1, path, "created");
        run->output = open(path, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    }
    if (run->output < 0)
        report_problem(&run->report, path, "the output directory cannot be opened: %s", strerror(errno));
    return run->output >= 0;
}

static void hide_from_source(struct run *run, const struct stat *st)
{
    struct link_rules *rules = &run->source.rules;

    rules->hidden[rules->hidden_count++] = identity_of(st);
}

/*
 * The lock file is removed at the end, so another process may hold a lock on a file that has no name any more. A lock
 * counts only if the file still has its name.
 */
static bool take_lock(struct run *run)
{
    for (;;) {
        struct flock lock;
        struct stat ours, named;
        struct identity a, b;

        run->lock = openat(run->output, LOCK_FILE, O_RDWR | O_CREAT | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC, 0666);
        if (run->lock < 0 || fstat(run->lock, &ours) != 0) {
            report_problem(&run->report, beside_path(run, LOCK_FILE), "cannot be opened: %s", strerror(errno));
            break;
        }
        if (!S_ISREG(ours.st_mode) || ours.st_size != 0) {
            report_problem(&run->report, beside_path(run, LOCK_FILE),
                           "this name is needed, but the file was not made by this program; move it away");
            break;
        }
        memset(&lock, 0, sizeof lock);
        lock.l_type = F_WRLCK;
        lock.l_whence = SEEK_SET;
        if (fcntl(run->lock, F_SETLK, &lock) != 0) {
            if (errno == EACCES || errno == EAGAIN)
                report_problem(&run->report, beside_path(run, LOCK_FILE),
                               "another run is writing to this output; try again when it has ended");
            else
                report_problem(&run->report, beside_path(run, LOCK_FILE), "cannot be locked: %s", strerror(errno));
            break;
        }
        if (fstatat(run->output, LOCK_FILE, &named, AT_SYMLINK_NOFOLLOW) == 0) {
            a = identity_of(&ours);
            b = identity_of(&named);
            if (same_file(&a, &b)) {
                hide_from_source(run, &ours);
                return true;
            }
        }
        file_close(run->lock);
    }
    file_close(run->lock);
    run->lock = -1;
    return false;
}

static void release_lock(struct run *run)
{
    if (run->lock < 0)
        return;
    if (unlinkat(run->output, LOCK_FILE, 0) != 0 && errno != ENOENT)
        report_problem(&run->report, beside_path(run, LOCK_FILE), "cannot be removed: %s", strerror(errno));
    file_close(run->lock);
    run->lock = -1;
}

/* Looks at the two output directories. Returns false if one that is to be written must not be touched. */
static bool check_trees(struct run *run)
{
    bool good = true;
    struct stat st;
    int kind;

    for (kind = 0; kind < KIND_COUNT; kind++) {
        const char *name = publish_dir_name((enum kind)kind);
        const bool wanted = run->set->make[kind];
        bool filled = false;
        int dir;

        if (fstatat(run->output, name, &st, AT_SYMLINK_NOFOLLOW) != 0) {
            if (errno == ENOENT)
                continue;
            report_problem(&run->report, beside_path(run, name), "cannot be examined: %s", strerror(errno));
            return false;
        }
        if (S_ISDIR(st.st_mode))
            hide_from_source(run, &st);
        if (!wanted)
            continue;
        if (!S_ISDIR(st.st_mode)) {
            report_problem(&run->report, beside_path(run, name),
                           S_ISLNK(st.st_mode) ? "it is a symbolic link, and nothing is written through it; remove it"
                                               : "it is not a directory; remove it or choose another place with --output");
            good = false;
            continue;
        }
        if (run->state.trees[kind] != NULL)
            continue;
        dir = dir_open(run->output, name, false);
        if (dir < 0 || !dir_list(dir, stop_at_first, &filled)) {
            report_problem(&run->report, beside_path(run, name), "cannot be read: %s", strerror(errno));
            good = false;
        } else if (filled) {
            report_problem(&run->report, beside_path(run, name),
                           "it is not empty, and there is no record that this program filled it; remove it or choose "
                           "another place with --output");
            good = false;
        }
        file_close(dir);
    }
    if (fstatat(run->output, STATE_FILE, &st, AT_SYMLINK_NOFOLLOW) == 0)
        hide_from_source(run, &st);
    return good;
}

static bool read_source(struct run *run)
{
    struct source *source = &run->source;
    const char *path = run->set->source;
    struct stat st;

    source->path = path;
    source->report = &run->report;
    source->ignore_links = run->set->ignore_links;
    source->all_names = run->set->all_names;
    if (fstat(run->output, &st) == 0)
        source->output = identity_of(&st);

    /* With everything else allowed, only a directory at or below the output is refused here. */
    source->rules.allow_outside = true;
    if (dir_locate(run->source_dir, &source->rules) == TARGET_HIDDEN) {
        report_problem(&run->report, path, "the source is inside of the output; choose another place with --output");
        return false;
    }
    source->rules.allow_outside = run->set->allow_outside;
    source_read(source, run->source_dir);
    if (stopped(run))
        return false;
    if (source->root->trouble != NULL) {
        report_problem(&run->report, path, "the source directory cannot be read: %s", source->root->trouble);
        return false;
    }
    if (source->hidden_names == 1)
        report_note(&run->report, NULL, "1 entry whose name starts with a dot was skipped; --all publishes it");
    else if (source->hidden_names > 1)
        report_note(&run->report, NULL, "%lu entries whose names start with a dot were skipped; --all publishes them",
                    source->hidden_names);
    return true;
}

static void report_trouble(struct run *run)
{
    const struct source_node *node;

    for (node = run->source.root; node != NULL; node = source_next(node))
        if (node->trouble != NULL)
            report_problem(&run->report, source_text(run, node), "cannot be read: %s; %s", node->trouble,
                           node->copy_kept ? KEPT : LEFT_OUT);
}

/* Writes the final state, unless the file already says the same. */
static void finish_state(struct run *run)
{
    struct buf text = {0};
    int kind;

    if (!run->leftovers)
        run->state.token[0] = '\0';
    if (!run->stop) {
        /* The files marked as recent have just been compared or copied. Those that are old enough by now lose the
         * mark, even if this is all that is new in the state. Otherwise each run would read them completely. */
        for (kind = 0; kind < KIND_COUNT; kind++) {
            struct node *node = run->set->make[kind] ? run->state.trees[kind] : NULL;

            for (; node != NULL; node = node_next(node, run->state.trees[kind]))
                if (node->have == COPY && node->want == COPY && !node->keep && node->recent && node->source_known &&
                    node->source->trouble == NULL && !is_recent(run, &node->source_stamp))
                    node->recent = false;
        }
    }
    state_write(&run->state, &text);
    if (run->announced || text.len != run->saved.len || memcmp(text.data, buf_text(&run->saved), text.len) != 0)
        write_state(run, &text);
    buf_free(&text);
}

static void work(struct run *run)
{
    int kind;

    if (!read_templates(run))
        return;
    run->source_dir = open(run->set->source, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (run->source_dir < 0) {
        report_problem(&run->report, run->set->source, "the source directory cannot be opened: %s", strerror(errno));
        return;
    }
    if (!open_output(run) || !take_lock(run) || !read_state(run) || !check_trees(run) ||
        !remove_unfinished_state(run) || !recover(run) || !read_source(run))
        return;
    for (kind = 0; kind < KIND_COUNT; kind++)
        if (run->set->make[kind] && run->state.trees[kind] == NULL)
            (run->state.trees[kind] = node_new(NULL, "", 0))->have = DIRECTORY;
    run->block = mem_new(BLOCK_SIZE);
    for (kind = 0; kind < KIND_COUNT; kind++)
        if (run->set->make[kind])
            publish_tree(run, (enum kind)kind);
    report_trouble(run);
    finish_state(run);
}

/* Memory has run out. What cannot be cleaned up here is left to the next run. */
static void abandon(void)
{
    struct run *run = active;

    active = NULL;
    if (run == NULL)
        return;
    if (run->writing_state)
        unlinkat(run->output, NEW_STATE_FILE, 0);
    if (run->root != NULL)
        discard_staged(run);
    release_lock(run);
}

int publish(const struct settings *settings, FILE *messages)
{
    struct run *run = mem_new(sizeof *run);
    int kind, code;

    run->set = settings;
    run->report.out = messages;
    run->report.verbosity = settings->verbosity;
    run->started = time(NULL);
    run->output = -1;
    run->lock = -1;
    run->source_dir = -1;
    active = run;
    mem_on_failure(abandon);

    work(run);

    release_lock(run);
    mem_on_failure(NULL);
    active = NULL;
    code = run->report.problems > 0 ? 1 : 0;
    source_free(&run->source);
    state_free(&run->state);
    file_close(run->source_dir);
    file_close(run->output);
    for (kind = 0; kind < KIND_COUNT; kind++)
        template_free(run->templates[kind]);
    buf_free(&run->saved);
    buf_free(&run->path);
    buf_free(&run->other_path);
    free(run->staged);
    free(run->entries);
    free(run->block);
    free(run);
    return code;
}
