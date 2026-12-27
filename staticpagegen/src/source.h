/* The source tree: read once at the start of a run and never changed. */
#ifndef SOURCE_H
#define SOURCE_H

#include "files.h"
#include "report.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* What tells one version of a file from another one. */
struct stamp {
    uint64_t ino;
    int64_t size;
    int64_t modified;
    int64_t changed;
    int32_t modified_ns;
    int32_t changed_ns;
};

struct stamp stamp_of(const struct stat *st);
bool same_stamp(const struct stamp *a, const struct stamp *b);

struct source_node {
    char *name;
    struct source_node *parent;
    struct source_node **children; /* sorted by the bytes of the name */
    size_t child_count;
    size_t index; /* in the list of the parent */
    bool is_dir;
    bool is_link;
    bool unknown; /* it could not be examined, so the next members and `is_dir` say nothing */
    struct identity id;
    struct stamp stamp;
    mode_t mode;

    /* Why the entry cannot be read. It is reported at the end, when it is known whether an older copy exists. */
    char *trouble;
    bool copy_kept;
};

struct source {
    const char *path;
    struct report *report;
    struct link_rules rules; /* `hidden` names the files and directories of the program itself */
    struct identity output;  /* the directory that holds the output directories */
    bool ignore_links;
    bool all_names;
    struct source_node *root;
    struct walker walker;
    unsigned long hidden_names; /* skipped because of a leading dot */
};

/* Reads the tree below the open directory `dir`. The other members have been set by the caller. The tree is not
 * complete if files_interrupted is set afterwards. */
void source_read(struct source *s, int dir);
void source_free(struct source *s);

/* Opens a file and says which version it is. Returns -1 with errno set. */
int source_open(struct source *s, const struct source_node *node, struct stat *st);

/* Remembers why an entry could not be read; the first reason wins. */
void source_set_trouble(struct source_node *node, const char *reason);

/* The next node in an order where each directory comes before its content, or NULL. */
struct source_node *source_next(const struct source_node *node);

/* Path for messages. */
const char *source_path(const struct source *s, const struct source_node *node, struct buf *out);

#endif
