/*
 * What the program has put into the output directories, and the text file that remembers it between runs.
 *
 * The text is nested like the output itself and holds single names only, never paths. A name that is empty, "."
 * or "..", or that contains a slash, makes the whole file invalid. So whatever the file says, it cannot name
 * anything outside of the output directories.
 */
#ifndef STATE_H
#define STATE_H

#include "mem.h"
#include "source.h"
#include "template.h"

#include <stdbool.h>
#include <stddef.h>

enum thing { NOTHING, DIRECTORY, COPY, PAGE };

struct node {
    char *name;
    struct node *parent;
    struct node **children; /* sorted by the bytes of the name */
    size_t child_count;
    size_t index; /* in the list of the parent */

    /* What the program made under this name. For a directory only the inode of the stamp counts. */
    enum thing have;
    struct stamp have_stamp;
    /* About to take the place of `have`. */
    enum thing next;
    struct stamp next_stamp;
    /* Between the announcement of a change and the change itself both are possible, or neither. Then only a file
     * that matches one of the two stamps is known to be made by the program. */
    bool doubtful;

    /* Of a copy: the version of the source it was made from. */
    struct stamp source_stamp;
    bool source_known;
    bool recent; /* the source was so new that its next version could carry the same stamp */
    bool binary;

    /* Used while a run is going on; not in the file. */
    enum thing want;
    struct source_node *source;
    char *temporary;    /* the present name of a directory that has not got its final one yet */
    bool keep;          /* leave this directory and everything in it as it is */
    bool foreign;       /* a file that the program did not make has this name */
};

#define TOKEN_LENGTH 32

struct state {
    struct node *trees[KIND_COUNT]; /* NULL if this kind was never made */
    /* Part of the names of the temporary files of the run that wrote the state; empty if that run came to its end. */
    char token[TOKEN_LENGTH + 1];
};

struct node *node_new(struct node *parent, const char *name, size_t length);
/* Frees a node with everything below it. The parent is not told. */
void node_free(struct node *node);
/* The next node in an order where each directory comes before its content, or NULL. */
struct node *node_next(const struct node *node, const struct node *top);
/* The same without going below `node`. */
struct node *node_skip(const struct node *node, const struct node *top);
/* The first and the next node in an order where each directory comes after its content. */
struct node *node_deepest(struct node *top);
struct node *node_next_up(const struct node *node, const struct node *top);

/* `out` has to be empty. */
void state_write(const struct state *s, struct buf *out);
/* Returns NULL, or says what is wrong with the text; `s` is empty then. */
const char *state_parse(struct state *s, const char *text, size_t length);
void state_free(struct state *s);

#endif
