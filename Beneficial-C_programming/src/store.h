/*
 * The cache. All files are in one directory of its own:
 *
 *   lock             held together by everyone who starts or adds a program, alone by the one who removes programs
 *   KEY.rec          the record of a program; it names the directory
 *   KEY-XXXXXX/NAME  the program
 *   KEY.XXXXXX       a record that is being written
 */
#ifndef STORE_H
#define STORE_H

#include "record.h"

#define KEY_LENGTH 40

struct store {
    char *directory;          /* may be missing if it was not to be created */
    int lock;
    unsigned long long limit; /* bytes */
};

/* The limit from C_CACHE_SIZE in KB. A wrong value gives a warning and the default. */
unsigned long long store_limit(void);

/* Returns null, or the reason why there is no usable cache. Without `create` nothing is changed on the disk. */
const char *open_store(struct store *store, bool create);

/*
 * The path of a stored program that is up to date, or null. The store stays locked until this process has become
 * the program, so nobody removes it meanwhile.
 */
char *find_stored(struct store *store, const char *key, struct record *record);

/* Copies a program into the store and returns its path there, or null after a warning. */
char *add_to_store(struct store *store, const char *key, struct record *record, const char *program);

/* Lets others remove programs again. */
void release_store(struct store *store);

struct store_summary {
    size_t programs;
    unsigned long long bytes;
};
struct store_summary summarize_store(struct store *store);

/* Returns the number of removed programs. */
size_t clear_store(struct store *store);

#endif
