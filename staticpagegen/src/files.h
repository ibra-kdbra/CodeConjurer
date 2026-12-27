/* File system access. Everything is opened relative to directories that are already open. */
#ifndef FILES_H
#define FILES_H

#include "mem.h"

#include <signal.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/stat.h>
#include <sys/types.h>

/* Which file or directory something is, whatever it is called. */
struct identity {
    bool known;
    dev_t dev;
    ino_t ino;
};

struct identity identity_of(const struct stat *st);
bool same_file(const struct identity *a, const struct identity *b);

/* Opens a directory for listing. `follow` allows `name` to be a symbolic link. */
int dir_open(int parent, const char *name, bool follow);

/*
 * Calls `visit` with every name in a directory except "." and "..", in no particular order. It stops when `visit`
 * returns false. Returns false with errno set if the directory cannot be read to the end.
 */
bool dir_list(int dir, bool (*visit)(void *context, const char *name), void *context);

/*
 * Reads the rest of an open text file. Text holds no NUL byte, so reading stops soon after the first one: whoever
 * looks at the text rejects it anyway, and a device or a file full of holes cannot use up the memory. Returns false
 * with errno set.
 */
bool file_read_text(int fd, struct buf *out);

/* Reads until the buffer is full or the file ends. Returns -1 with errno set. */
ssize_t file_read(int fd, char *buffer, size_t size);

/* Returns false with errno set. */
bool file_write(int fd, const char *bytes, size_t length);

/* Set by a signal handler. Reading and writing then fail with EINTR instead of waiting for something slow. */
extern volatile sig_atomic_t files_interrupted;

/* Like close(), but keeps errno and ignores -1. */
void file_close(int fd);

/*
 * Removes a directory that holds only directories, however deep they are. If anything else is in there, it stops
 * and returns false; files are never removed.
 */
bool dir_remove_hollow(int parent, const char *name);

/* ---- Symbolic links ---- */

enum target_kind {
    TARGET_FILE,    /* regular file */
    TARGET_DIR,
    TARGET_SPECIAL, /* socket, FIFO, device */
    TARGET_MISSING, /* dangling link; also a path that goes through something that is not a directory */
    TARGET_LOOP,    /* links that lead to each other */
    TARGET_OUTSIDE, /* the end of the link is not below `inside` */
    TARGET_HIDDEN,  /* the end of the link is, or is below, one of `hidden` */
    TARGET_ERROR    /* errno is set */
};

struct link_rules {
    struct identity inside;
    bool allow_outside;
    struct identity hidden[4];
    size_t hidden_count;
};

struct target {
    /* The directory itself (TARGET_DIR), or the directory that holds `name` (TARGET_FILE). */
    int dir;
    struct buf name;
    struct stat st;
};

/* Tells whether an open directory is inside (TARGET_DIR), outside or hidden by walking up from it. */
enum target_kind dir_locate(int dir, const struct link_rules *rules);

/* Follows a link step by step, so that the answer and the opened directory belong together. */
enum target_kind link_follow(int dir, const char *name, const struct link_rules *rules, struct target *target);
void target_free(struct target *target);

/* ---- Directories of a tree, opened as they are needed ---- */

/*
 * Gives access to the directories of a tree of any depth with a limited number of open files. `parent` returns the
 * node above, and NULL for the root; `open` opens the directory of a node inside of its parent and returns -1 with
 * errno set if that fails.
 */
struct walker {
    int root;
    const void *root_node;
    const void *(*parent)(const void *node);
    int (*open)(void *context, int parent_dir, const void *node);
    void *context;
    struct {
        const void *node;
        int fd;
        unsigned long used;
    } slots[48];
    size_t slot_count;
    size_t slot_limit;
    unsigned long clock;
    const void **chain;
    size_t chain_capacity;
};

void walker_init(struct walker *w, int root, const void *root_node, const void *(*parent)(const void *),
                 int (*open)(void *, int, const void *), void *context);
/* Returns the directory of a node or -1 with errno set. It belongs to the walker and is valid until the next call. */
int walker_dir(struct walker *w, const void *node);
/* Closes the directory of one node. */
void walker_forget(struct walker *w, const void *node);
void walker_free(struct walker *w);

#endif
