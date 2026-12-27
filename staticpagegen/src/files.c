/* O_PATH lets a link lead through directories that may be passed but not listed, like O_SEARCH of POSIX. */
#define _GNU_SOURCE
#include "platform.h"

#include "files.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <unistd.h>

#if defined(O_SEARCH)
#define PASS_THROUGH O_SEARCH
#elif defined(O_PATH)
#define PASS_THROUGH O_PATH
#else
#define PASS_THROUGH O_RDONLY
#endif

volatile sig_atomic_t files_interrupted;

/* The number of links in one path that Linux follows, too. */
#define MAX_LINKS 40

struct identity identity_of(const struct stat *st)
{
    struct identity id;

    memset(&id, 0, sizeof id);
    id.known = true;
    id.dev = st->st_dev;
    id.ino = st->st_ino;
    return id;
}

bool same_file(const struct identity *a, const struct identity *b)
{
    return a->known && b->known && a->dev == b->dev && a->ino == b->ino;
}

void file_close(int fd)
{
    int saved = errno;

    if (fd >= 0)
        close(fd);
    errno = saved;
}

int dir_open(int parent, const char *name, bool follow)
{
    return openat(parent, name, O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOCTTY | (follow ? 0 : O_NOFOLLOW));
}

bool dir_list(int dir, bool (*visit)(void *context, const char *name), void *context)
{
    /* A new open file description, because the position in the directory is part of it. */
    int fd = dir_open(dir, ".", false);
    DIR *stream;
    int error;

    if (fd < 0)
        return false;
    stream = fdopendir(fd);
    if (stream == NULL) {
        file_close(fd);
        return false;
    }
    for (;;) {
        struct dirent *entry;

        errno = 0;
        entry = readdir(stream);
        if (entry == NULL)
            break;
        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
            continue;
        if (!visit(context, entry->d_name)) {
            errno = 0;
            break;
        }
    }
    error = errno;
    closedir(stream);
    errno = error;
    return error == 0;
}

ssize_t file_read(int fd, char *buffer, size_t size)
{
    size_t done = 0;

    while (done < size) {
        ssize_t got = read(fd, buffer + done, size - done);

        if (got < 0 && errno == EINTR && !files_interrupted)
            continue;
        if (got < 0)
            return -1;
        if (got == 0)
            break;
        done += (size_t)got;
    }
    return (ssize_t)done;
}

bool file_read_text(int fd, struct buf *out)
{
    const size_t block = 65536;

    for (;;) {
        ssize_t got;

        buf_reserve(out, block);
        got = file_read(fd, out->data + out->len, block);
        if (got < 0)
            return false;
        out->len += (size_t)got;
        out->data[out->len] = '\0';
        if ((size_t)got < block || memchr(out->data + out->len - block, '\0', block) != NULL)
            return true;
    }
}

bool file_write(int fd, const char *bytes, size_t length)
{
    while (length > 0) {
        ssize_t written = write(fd, bytes, length);

        if (written < 0 && errno == EINTR && !files_interrupted)
            continue;
        if (written < 0)
            return false;
        bytes += written;
        length -= (size_t)written;
    }
    return true;
}

/* ---- Removing directories ---- */

struct first_dir {
    int dir;
    struct buf name;
    bool found;
};

static bool find_dir(void *context, const char *name)
{
    struct first_dir *search = context;
    struct stat st;

    if (fstatat(search->dir, name, &st, AT_SYMLINK_NOFOLLOW) != 0 || !S_ISDIR(st.st_mode))
        return true;
    buf_clear(&search->name);
    buf_str(&search->name, name);
    search->found = true;
    return false;
}

bool dir_remove_hollow(int parent, const char *name)
{
    /* The names of the directories on the way down, one after the other, each followed by its NUL. */
    struct buf names = {0};
    struct first_dir search = {-1, {0}, false};
    size_t depth = 0;
    bool good = true;
    int dir = dir_open(parent, name, false);

    if (dir < 0)
        return errno == ENOENT;
    while (good) {
        search.dir = dir;
        search.found = false;
        good = dir_list(dir, find_dir, &search);
        if (!good)
            break;
        if (search.found) {
            int below = dir_open(dir, buf_text(&search.name), false);

            good = below >= 0;
            if (good) {
                file_close(dir);
                dir = below;
                buf_add(&names, buf_text(&search.name), search.name.len + 1);
                depth++;
            }
        } else if (depth == 0) {
            break;
        } else {
            /* These directories were made by mkdir(), so ".." is where we came from. */
            int above = dir_open(dir, "..", false);
            size_t start = names.len - 1;

            while (start > 0 && names.data[start - 1] != '\0')
                start--;
            good = above >= 0 && unlinkat(above, names.data + start, AT_REMOVEDIR) == 0;
            if (above >= 0) {
                file_close(dir);
                dir = above;
            }
            names.len = start;
            depth--;
        }
    }
    file_close(dir);
    if (good)
        good = unlinkat(parent, name, AT_REMOVEDIR) == 0;
    buf_free(&names);
    buf_free(&search.name);
    return good;
}

/* ---- Symbolic links ---- */

static bool read_link(int dir, const char *name, struct buf *out)
{
    size_t room = 256;

    for (;;) {
        ssize_t length;

        buf_clear(out);
        buf_reserve(out, room);
        length = readlinkat(dir, name, out->data, room);
        if (length < 0)
            return false;
        if ((size_t)length < room) {
            out->len = (size_t)length;
            out->data[length] = '\0';
            return true;
        }
        room = mem_sum(room, room);
    }
}

static int pass_through(int dir, const char *name)
{
    return openat(dir, name, PASS_THROUGH | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
}

enum target_kind dir_locate(int dir, const struct link_rules *rules)
{
    struct stat st;
    struct identity here;
    enum target_kind result = TARGET_ERROR;
    int current = dir;
    bool inside = false;

    if (fstat(dir, &st) != 0)
        return TARGET_ERROR;
    here = identity_of(&st);
    for (;;) {
        struct identity above;
        size_t i;
        int up;

        for (i = 0; i < rules->hidden_count; i++) {
            if (same_file(&here, &rules->hidden[i])) {
                result = TARGET_HIDDEN;
                goto done;
            }
        }
        inside = inside || same_file(&here, &rules->inside);
        if (inside) {
            result = TARGET_DIR;
            goto done;
        }
        up = pass_through(current, "..");
        if (up < 0)
            goto done;
        if (current != dir)
            file_close(current);
        current = up;
        if (fstat(up, &st) != 0)
            goto done;
        above = identity_of(&st);
        if (same_file(&above, &here)) {
            result = rules->allow_outside ? TARGET_DIR : TARGET_OUTSIDE;
            goto done;
        }
        here = above;
    }
done:
    if (current != dir)
        file_close(current);
    return result;
}

/* Cuts the first component off a path. Returns false if there is none. */
static bool next_component(struct buf *path, struct buf *component)
{
    size_t start = 0, end;

    while (start < path->len && path->data[start] == '/')
        start++;
    end = start;
    while (end < path->len && path->data[end] != '/')
        end++;
    buf_clear(component);
    if (end == start)
        return false;
    buf_add(component, path->data + start, end - start);
    memmove(path->data, path->data + end, path->len - end + 1);
    path->len -= end;
    return true;
}

static enum target_kind failed_step(void)
{
    if (errno == ENOENT || errno == ENOTDIR)
        return TARGET_MISSING;
    return errno == ELOOP ? TARGET_LOOP : TARGET_ERROR;
}

static enum target_kind walk_link(const char *name, const struct link_rules *rules, struct target *target,
                                  struct buf *rest, struct buf *step, struct buf *link)
{
    int links = 0;
    size_t i;

    buf_str(rest, name);
    while (next_component(rest, step)) {
        const char *part = buf_text(step);
        struct identity id;
        int next;

        if (strcmp(part, ".") == 0)
            continue;
        if (strcmp(part, "..") != 0) {
            if (fstatat(target->dir, part, &target->st, AT_SYMLINK_NOFOLLOW) != 0)
                return failed_step();
            if (S_ISLNK(target->st.st_mode)) {
                if (++links > MAX_LINKS)
                    return TARGET_LOOP;
                if (!read_link(target->dir, part, link))
                    return failed_step();
                if (link->len == 0)
                    return TARGET_MISSING;
                if (link->data[0] == '/') {
                    next = pass_through(target->dir, "/");
                    if (next < 0)
                        return failed_step();
                    file_close(target->dir);
                    target->dir = next;
                }
                /* What is left of the path belongs behind the text of the link. */
                buf_str(link, buf_text(rest));
                buf_clear(rest);
                buf_str(rest, buf_text(link));
                continue;
            }
            if (!S_ISDIR(target->st.st_mode)) {
                enum target_kind where;

                if (rest->len > 0)
                    return TARGET_MISSING;
                id = identity_of(&target->st);
                for (i = 0; i < rules->hidden_count; i++)
                    if (same_file(&id, &rules->hidden[i]))
                        return TARGET_HIDDEN;
                where = dir_locate(target->dir, rules);
                if (where != TARGET_DIR)
                    return where;
                buf_clear(&target->name);
                buf_str(&target->name, part);
                return S_ISREG(target->st.st_mode) ? TARGET_FILE : TARGET_SPECIAL;
            }
        }
        next = pass_through(target->dir, part);
        if (next < 0)
            return failed_step();
        file_close(target->dir);
        target->dir = next;
    }
    if (fstat(target->dir, &target->st) != 0)
        return TARGET_ERROR;
    return dir_locate(target->dir, rules);
}

enum target_kind link_follow(int dir, const char *name, const struct link_rules *rules, struct target *target)
{
    struct buf rest = {0}, step = {0}, link = {0};
    enum target_kind kind;
    int error;

    memset(target, 0, sizeof *target);
    target->dir = pass_through(dir, ".");
    kind = target->dir < 0 ? TARGET_ERROR : walk_link(name, rules, target, &rest, &step, &link);
    error = errno;
    buf_free(&rest);
    buf_free(&step);
    buf_free(&link);
    errno = error;
    return kind;
}

void target_free(struct target *target)
{
    file_close(target->dir);
    target->dir = -1;
    buf_free(&target->name);
}

/* ---- Walker ---- */

void walker_init(struct walker *w, int root, const void *root_node, const void *(*parent)(const void *),
                 int (*open)(void *, int, const void *), void *context)
{
    struct rlimit limit;

    memset(w, 0, sizeof *w);
    /* Two walkers and a handful of single files have to share what the system allows. */
    w->slot_limit = sizeof w->slots / sizeof w->slots[0];
    if (getrlimit(RLIMIT_NOFILE, &limit) == 0 && limit.rlim_cur / 4 < w->slot_limit)
        w->slot_limit = limit.rlim_cur >= 8 ? (size_t)limit.rlim_cur / 4 : 2;
    w->root = root;
    w->root_node = root_node;
    w->parent = parent;
    w->open = open;
    w->context = context;
}

static int cached_dir(struct walker *w, const void *node)
{
    size_t i;

    if (node == w->root_node)
        return w->root;
    for (i = 0; i < w->slot_count; i++) {
        if (w->slots[i].node == node) {
            w->slots[i].used = ++w->clock;
            return w->slots[i].fd;
        }
    }
    return -1;
}

static void drop_slot(struct walker *w, size_t index)
{
    file_close(w->slots[index].fd);
    w->slots[index] = w->slots[--w->slot_count];
}

/* Closes the directory that was not needed for the longest time, but never `keep`. */
static bool drop_oldest(struct walker *w, int keep)
{
    size_t i, oldest = w->slot_count;

    for (i = 0; i < w->slot_count; i++)
        if (w->slots[i].fd != keep && (oldest == w->slot_count || w->slots[i].used < w->slots[oldest].used))
            oldest = i;
    if (oldest == w->slot_count)
        return false;
    drop_slot(w, oldest);
    return true;
}

int walker_dir(struct walker *w, const void *node)
{
    size_t missing = 0;
    int dir;

    while ((dir = cached_dir(w, node)) < 0) {
        w->chain = mem_grow(w->chain, missing, &w->chain_capacity, sizeof *w->chain);
        w->chain[missing++] = node;
        node = w->parent(node);
    }
    while (missing > 0) {
        int next;

        node = w->chain[--missing];
        if (w->slot_count == w->slot_limit)
            drop_oldest(w, dir);
        while ((next = w->open(w->context, dir, node)) < 0)
            if ((errno != EMFILE && errno != ENFILE) || !drop_oldest(w, dir))
                return -1;
        w->slots[w->slot_count].node = node;
        w->slots[w->slot_count].fd = next;
        w->slots[w->slot_count].used = ++w->clock;
        w->slot_count++;
        dir = next;
    }
    return dir;
}

void walker_forget(struct walker *w, const void *node)
{
    size_t i;

    for (i = 0; i < w->slot_count; i++) {
        if (w->slots[i].node == node) {
            drop_slot(w, i);
            return;
        }
    }
}

void walker_free(struct walker *w)
{
    while (w->slot_count > 0)
        drop_slot(w, w->slot_count - 1);
    free(w->chain);
    w->chain = NULL;
    w->chain_capacity = 0;
}
