/* UTF-8, column widths and the characters as a person sees them.
 *
 * A "cluster" is what the cursor steps over: a base character with its combining marks, a tab,
 * a control character, or one byte that is not valid UTF-8. */
#ifndef MOJAN_UTF8_H
#define MOJAN_UTF8_H

#include "platform.h"

/* Length of the valid sequence at `s` (1 to 4) or 0 if the first byte starts none. */
size_t utf8_decode(const char *s, size_t n, uint32_t *cp);
/* Writes up to 4 bytes and returns their number; 0 for a value that is no character. */
size_t utf8_encode(uint32_t cp, char *out);
/* 0 for combining marks, 2 for wide characters, 1 for the others, -1 for characters that have
 * no visible form and are therefore shown as a number. */
int cp_width(uint32_t cp);
/* Small letter for a capital letter; the UTF-8 length never changes. */
uint32_t cp_fold(uint32_t cp);
bool cp_is_word(uint32_t cp);

enum cluster_kind {
    CLUSTER_TEXT,    /* base character with marks */
    CLUSTER_TAB,
    CLUSTER_CONTROL, /* shown as ^A */
    CLUSTER_BYTE,    /* invalid byte, shown as <ff> */
    CLUSTER_CODE     /* shown as <U+200B> */
};

struct cluster {
    size_t len;
    int width; /* columns */
    enum cluster_kind kind;
    uint32_t cp; /* first character, or the byte */
};

/* `off` has to be the start of a cluster and less than `n`; `col` is its column. */
struct cluster cluster_at(const char *s, size_t n, size_t off, size_t col, int tab);
/* Start of the cluster that ends at `off` > 0. */
size_t cluster_prev(const char *s, size_t n, size_t off);
/* `off` itself if a cluster starts there, otherwise the end of the cluster around it. */
size_t cluster_snap(const char *s, size_t n, size_t off);

/* Column of byte `off` and the byte at the last cluster start not behind column `col`. */
size_t column_of(const char *s, size_t n, size_t off, int tab);
size_t offset_of(const char *s, size_t n, size_t col, int tab);

/* Visible form of a cluster of the kinds CONTROL, BYTE and CODE, at most 12 characters. */
void cluster_label(const struct cluster *c, char out[16]);

#endif
