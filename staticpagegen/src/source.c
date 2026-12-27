#include "platform.h"

#include "source.h"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>

struct stamp stamp_of(const struct stat *st)
{
    struct stamp stamp;

    memset(&stamp, 0, sizeof stamp);
    stamp.ino = (uint64_t)st->st_ino;
    stamp.size = (int64_t)st->st_size;
    stamp.modified = (int64_t)MODIFIED_TIME(st).tv_sec;
    stamp.modified_ns = (int32_t)MODIFIED_TIME(st).tv_nsec;
    stamp.changed = (int64_t)CHANGED_TIME(st).tv_sec;
    stamp.changed_ns = (int32_t)CHANGED_TIME(st).tv_nsec;
    return stamp;
}

bool same_stamp(const struct stamp *a, const struct stamp *b)
{
    return a->ino == b->ino && a->size == b->size && a->modified == b->modified && a->modified_ns == b->modified_ns &&
           a->changed == b->changed && a->changed_ns == b->changed_ns;
}

static const void *parent_of(const void *node)
{
    return ((const struct source_node *)node)->parent;
}

static int open_node(void *context, int parent, const void *item)
{
    const struct source *s = context;
    const struct source_node *node = item;
    struct identity id;
    struct stat st;
    int dir = -1;

    if (node->is_link) {
        struct target target;
        enum target_kind kind = link_follow(parent, node->name, &s->rules, &target);

        if (kind == TARGET_DIR)
            dir = dir_open(target.dir, ".", false);
        else if (kind != TARGET_ERROR)
            errno = ENOENT;
        target_free(&target);
    } else {
        dir = dir_open(parent, node->name, false);
    }
    if (dir < 0)
        return -1;
    /* A directory that was exchanged after it had been read must not lead somewhere else. */
    if (fstat(dir, &st) == 0) {
        id = identity_of(&st);
        if (same_file(&id, &node->id))
            return dir;
        errno = ESTALE;
    }
    file_close(dir);
    return -1;
}

int source_open(struct source *s, const struct source_node *node, struct stat *st)
{
    /* O_NONBLOCK, because something could have put a FIFO there since the tree was read. */
    const int flags = O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_NOCTTY | O_CLOEXEC;
    int dir = walker_dir(&s->walker, node->parent);
    int fd = -1;

    if (dir < 0)
        return -1;
    if (node->is_link) {
        struct target target;
        enum target_kind kind = link_follow(dir, node->name, &s->rules, &target);

        if (kind == TARGET_FILE)
            fd = openat(target.dir, buf_text(&target.name), flags);
        else if (kind != TARGET_ERROR)
            errno = ENOENT;
        target_free(&target);
    } else {
        fd = openat(dir, node->name, flags);
    }
    if (fd < 0)
        return -1;
    if (fstat(fd, st) == 0) {
        if (S_ISREG(st->st_mode))
            return fd;
        errno = ESTALE;
    }
    file_close(fd);
    return -1;
}

void source_set_trouble(struct source_node *node, const char *reason)
{
    if (node->trouble == NULL)
        node->trouble = mem_copy(reason, strlen(reason));
}

const char *source_path(const struct source *s, const struct source_node *node, struct buf *out)
{
    const struct source_node *step;
    size_t length = 0, at;

    for (step = node; step->parent != NULL; step = step->parent)
        length = mem_sum(length, strlen(step->name) + 1);
    buf_clear(out);
    buf_str(out, s->path);
    while (out->len > 1 && out->data[out->len - 1] == '/')
        out->data[--out->len] = '\0';
    if (length > 0 && out->data[out->len - 1] == '/')
        out->data[--out->len] = '\0';
    buf_reserve(out, length);
    at = out->len + length;
    out->len = at;
    out->data[at] = '\0';
    for (step = node; step->parent != NULL; step = step->parent) {
        const size_t size = strlen(step->name);

        at -= size;
        memcpy(out->data + at, step->name, size);
        out->data[--at] = '/';
    }
    return out->data;
}

struct source_node *source_next(const struct source_node *node)
{
    if (node->child_count > 0)
        return node->children[0];
    while (node->parent != NULL) {
        if (node->index + 1 < node->parent->child_count)
            return node->parent->children[node->index + 1];
        node = node->parent;
    }
    return NULL;
}

struct name_list {
    char **names;
    size_t count, capacity;
};

static bool collect_name(void *context, const char *name)
{
    struct name_list *list = context;

    list->names = mem_grow(list->names, list->count, &list->capacity, sizeof *list->names);
    list->names[list->count++] = mem_copy(name, strlen(name));
    return true;
}

static int compare_names(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

static bool is_own(const struct source *s, const struct stat *st)
{
    struct identity id = identity_of(st);
    size_t i;

    for (i = 0; i < s->rules.hidden_count; i++)
        if (same_file(&id, &s->rules.hidden[i]))
            return true;
    return false;
}

static bool is_loop(const struct source_node *parent, const struct identity *id)
{
    for (; parent != NULL; parent = parent->parent)
        if (same_file(&parent->id, id))
            return true;
    return false;
}

/* Follows a link inside the tree. Returns false if the entry is to be left out. */
static bool check_link(struct source *s, int dir, struct source_node *node, struct stat *st)
{
    struct buf path = {0};
    struct target target;
    enum target_kind kind = link_follow(dir, node->name, &s->rules, &target);

    if (kind == TARGET_ERROR) {
        node->unknown = true;
        source_set_trouble(node, strerror(errno));
    }
    source_path(s, node, &path);
    *st = target.st;
    target_free(&target);
    switch (kind) {
    case TARGET_FILE:
    case TARGET_DIR:
    case TARGET_ERROR:
        break;
    case TARGET_SPECIAL:
        report_detail(s->report, 2, path.data, "ignored; neither a file nor a directory");
        break;
    case TARGET_HIDDEN:
        report_detail(s->report, 2, path.data, "ignored; leads to the output");
        break;
    case TARGET_MISSING:
        report_problem(s->report, path.data, "left out; the target of the link does not exist");
        break;
    case TARGET_LOOP:
        report_problem(s->report, path.data, "left out; the link leads back to itself");
        break;
    case TARGET_OUTSIDE:
        report_problem(s->report, path.data,
                       "left out; the link leads out of the source directory (--allow-outside-links permits that)");
        break;
    }
    buf_free(&path);
    return kind == TARGET_FILE || kind == TARGET_DIR || kind == TARGET_ERROR;
}

static void node_free(struct source_node *node)
{
    free(node->children);
    free(node->trouble);
    free(node->name);
    free(node);
}

/* Examines one name. Returns false if the directory turns out to be unreadable. */
static bool add_child(struct source *s, int dir, struct source_node *parent, const char *name, size_t *capacity)
{
    struct source_node *node;
    struct buf path = {0};
    struct stat st;
    bool wanted = false;
    int error = 0;

    if (fstatat(dir, name, &st, AT_SYMLINK_NOFOLLOW) != 0) {
        error = errno;
        if (error == EACCES)
            return false;
        if (error == ENOENT)
            return true; /* removed since the directory was listed */
    } else if (is_own(s, &st)) {
        return true;
    }
    node = mem_new(sizeof *node);
    node->name = mem_copy(name, strlen(name));
    node->parent = parent;
    if (name[0] == '.' && !s->all_names) {
        s->hidden_names++;
        report_detail(s->report, 2, source_path(s, node, &path), "ignored; the name starts with a dot");
    } else if (error != 0) {
        node->unknown = true;
        source_set_trouble(node, strerror(error));
        wanted = true;
    } else if (S_ISLNK(st.st_mode)) {
        node->is_link = true;
        if (s->ignore_links)
            report_detail(s->report, 2, source_path(s, node, &path), "ignored; symbolic link");
        else
            wanted = check_link(s, dir, node, &st);
    } else if (S_ISREG(st.st_mode) || S_ISDIR(st.st_mode)) {
        wanted = true;
    } else {
        report_detail(s->report, 2, source_path(s, node, &path), "ignored; neither a file nor a directory");
    }
    if (wanted && !node->unknown) {
        node->is_dir = S_ISDIR(st.st_mode);
        node->id = identity_of(&st);
        node->stamp = stamp_of(&st);
        node->mode = st.st_mode;
        if (node->is_dir && is_loop(parent, &node->id)) {
            report_problem(s->report, source_path(s, node, &path),
                           "left out; the link leads to a directory that contains it");
            wanted = false;
        }
    }
    buf_free(&path);
    if (!wanted) {
        node_free(node);
        return true;
    }
    parent->children = mem_grow(parent->children, parent->child_count, capacity, sizeof(struct source_node *));
    node->index = parent->child_count;
    parent->children[parent->child_count++] = node;
    return true;
}

static void drop_children(struct source_node *node)
{
    while (node->child_count > 0)
        node_free(node->children[--node->child_count]);
}

static void read_dir(struct source *s, struct source_node *node)
{
    struct name_list list = {NULL, 0, 0};
    size_t i, capacity = 0;
    int dir = walker_dir(&s->walker, node);
    bool readable = dir >= 0 && dir_list(dir, collect_name, &list);
    int error = errno;

    if (list.count > 0)
        qsort(list.names, list.count, sizeof *list.names, compare_names);
    for (i = 0; i < list.count; i++) {
        if (readable && !files_interrupted) {
            readable = add_child(s, dir, node, list.names[i], &capacity);
            error = errno;
        }
        free(list.names[i]);
    }
    free(list.names);
    if (!readable) {
        source_set_trouble(node, strerror(error));
        drop_children(node);
    }
}

/*
 * Every run changes the time of the directory that holds the output. A page that shows this time would never come to
 * rest, so the directory counts as new as the newest entry in it.
 */
static void set_steady_time(struct source_node *dir)
{
    size_t i;

    dir->stamp.modified = 0;
    for (i = 0; i < dir->child_count; i++)
        if (dir->children[i]->stamp.modified > dir->stamp.modified)
            dir->stamp.modified = dir->children[i]->stamp.modified;
}

void source_read(struct source *s, int dir)
{
    struct source_node *node;
    struct stat st;

    s->root = mem_new(sizeof *s->root);
    s->root->name = mem_copy("", 0);
    s->root->is_dir = true;
    walker_init(&s->walker, dir, s->root, parent_of, open_node, s);
    if (fstat(dir, &st) != 0) {
        source_set_trouble(s->root, strerror(errno));
        return;
    }
    s->root->id = identity_of(&st);
    s->root->stamp = stamp_of(&st);
    s->root->mode = st.st_mode;
    s->rules.inside = s->root->id;
    for (node = s->root; node != NULL && !files_interrupted;) {
        struct source_node *parent = node->parent;

        if (node->is_dir)
            read_dir(s, node);
        if (same_file(&node->id, &s->output))
            set_steady_time(node);
        if (parent != NULL && node->is_dir && node->child_count == 0 && node->trouble == NULL &&
            same_file(&node->id, &s->output)) {
            /* The directory for the output would be an empty page if there is nothing else in it. */
            size_t i;

            for (i = node->index + 1; i < parent->child_count; i++) {
                parent->children[i - 1] = parent->children[i];
                parent->children[i - 1]->index = i - 1;
            }
            parent->child_count--;
            i = node->index;
            walker_forget(&s->walker, node);
            node_free(node);
            /* Go on with the entry that took the place, or with what follows the parent. */
            if (i < parent->child_count) {
                node = parent->children[i];
            } else {
                struct source_node end = {0};

                end.parent = parent;
                end.index = i;
                node = source_next(&end);
            }
            continue;
        }
        node = source_next(node);
    }
}

void source_free(struct source *s)
{
    struct source_node *node = s->root;

    /* The last entry of each list goes first, so that no index has to be kept up to date. */
    while (node != NULL) {
        struct source_node *parent;

        if (node->child_count > 0) {
            node = node->children[node->child_count - 1];
            continue;
        }
        parent = node->parent;
        if (parent != NULL)
            parent->child_count--;
        node_free(node);
        node = parent;
    }
    if (s->root != NULL)
        walker_free(&s->walker);
    s->root = NULL;
}
