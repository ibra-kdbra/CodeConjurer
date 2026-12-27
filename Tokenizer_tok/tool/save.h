/* An output file that replaces the old one only when it is complete. */
#ifndef SAVE_H
#define SAVE_H

#include <stdbool.h>
#include <stdio.h>
#include <sys/stat.h>

typedef struct saved_file {
    FILE *stream; /* write to this */
    char *target; /* the file to replace, NULL if stream is written directly */
    char *name;   /* the new file, in the same directory */
    bool exists;  /* there is an old file, */
    struct stat old; /* and this is its state */
} saved_file;

/* Both return false with errno set on failure. */

bool save_open(saved_file *file, const char *path);

/* Closes the stream and puts the new file in the place of the old one. If good
 * is false or something fails, the new file is removed and the old one stays. */
bool save_close(saved_file *file, bool good);

#endif
