/* Reading and writing files so that no content is ever lost. */
#ifndef MOJAN_FILEIO_H
#define MOJAN_FILEIO_H

#include "platform.h"
#include "text.h"

#include <sys/stat.h>
#include <sys/types.h>

/* The system calls that are used here. The tests put their own in place to let them fail. */
struct system_calls {
    int (*open)(const char *path, int flags, mode_t mode);
    ssize_t (*read)(int fd, void *buf, size_t n);
    ssize_t (*write)(int fd, const void *buf, size_t n);
    int (*fsync)(int fd);
    int (*close)(int fd);
    int (*fstat)(int fd, struct stat *st);
    int (*stat)(const char *path, struct stat *st);
    int (*access)(const char *path, int mode);
    int (*rename)(const char *from, const char *to);
    int (*link)(const char *from, const char *to);
    int (*unlink)(const char *path);
    int (*fchmod)(int fd, mode_t mode);
    int (*fchown)(int fd, uid_t uid, gid_t gid);
    int (*ftruncate)(int fd, off_t size);
    int (*allocate)(int fd, off_t from, off_t len); /* returns the error like posix_fallocate */
    ssize_t (*readlink)(const char *path, char *out, size_t size);
};
extern const struct system_calls real_calls;
extern const struct system_calls *sys;

/* What a file looked like. Two files with different looks can still have the same content, which
 * the hash tells. */
struct file_look {
    bool exists;
    dev_t dev;
    ino_t ino;
    off_t size;
    int64_t mtime, ctime; /* nanoseconds */
    uint64_t hash;
};

#define REASON_SIZE 512

/* Reads a whole regular file; the block comes from mem_alloc. When it fails, `reason` says why
 * and `missing` whether there simply is no such file. */
bool file_read(const char *path, char **block, size_t *n, struct file_look *look, bool *missing,
               char reason[REASON_SIZE]);
/* True if the file exists and this user may not write to it. */
bool file_is_protected(const char *path);

/* What is written: the lines of a text with something before and behind. */
struct content {
    const struct text *text;
    const char *head, *tail;
};

enum save_result {
    SAVED,
    SAVE_WOULD_REPLACE, /* another file has this name */
    SAVE_WOULD_LOSE,    /* the file was changed by someone else */
    SAVE_WOULD_RISK,    /* it has to be written in place, and there is no room for a copy */
    SAVE_FAILED         /* the file has its old content unless `damaged` or `unsure` is set */
};

struct save_job {
    const char *path;
    struct content content;
    const struct file_look *known;   /* the file the document came from, or NULL */
    bool own_name;                   /* `path` is the name of the document */
    const struct file_look *allowed; /* the user agreed to replace the file that looks like this */
    bool risk;                       /* the user agreed to write without a copy */
    /* results */
    struct file_look look; /* of the new file, or of the one in the way */
    bool touched;          /* SAVE_FAILED, but `look` tells how the file looks now */
    bool damaged;          /* SAVE_FAILED, and the old content could not be put back */
    bool unsure;           /* SAVE_FAILED: the new file is there, but a power cut may undo that */
    size_t bytes;
    char reason[REASON_SIZE];
    char copy[4096]; /* if damaged: the file with the new text, or empty */
};

enum save_result file_save(struct save_job *job);

/* Writes the text to PATH.save, PATH.save.1 and so on, or to a file of this name in the home
 * directory or the directory for temporary files. Uses only calls that are allowed in a signal
 * handler. `path` may be NULL. Returns the name of the new file, or NULL with the reason in errno. */
const char *file_rescue(const char *path, const struct content *content);
/* Finds out the directories for file_rescue(); has to be called before. */
void file_rescue_prepare(void);
/* Is there a file with a rescued text for `path`? Returns the name of the newest one or NULL. */
const char *file_find_rescued(const char *path);

#endif
