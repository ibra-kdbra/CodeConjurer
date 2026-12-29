#include "record.h"
#include "digest.h"
#include "request.h"

#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const char title[] = "c-record 1";

void record_obstacle(struct record *record, const char *format, ...)
{
    if (record->obstacle)
        return;
    char text[1024];
    va_list values;
    va_start(values, format);
    vsnprintf(text, sizeof text, format, values);
    va_end(values);
    record->obstacle = keep_text(text);
}

static void add_fact(struct record *record, enum fact_kind kind, const char *path, const char *state)
{
    if (record->count == record->room) {
        size_t room = record->room ? record->room * 2 : 256;
        struct fact *larger = keep(room * sizeof *larger);
        if (record->count)
            memcpy(larger, record->fact, record->count * sizeof *larger);
        record->fact = larger;
        record->room = room;
    }
    record->fact[record->count++] = (struct fact){kind, path, state};
}

/* False if the same question was already answered. */
static bool is_new(struct record *record, char kind, const char *path)
{
    return set_add(&record->known, joined((char[]){kind, 0}, path, NULL));
}

static bool is_late(const struct record *record, struct timespec time)
{
    return compare_times(time, record->start) > 0;
}

static void record_change(struct record *record, const char *path)
{
    record_obstacle(record, "%s was changed while the compiler was running", path);
}

/*
 * A path can lead to another file without a trace in that file: somebody has changed a symbolic link on the way, or has
 * moved a directory to this place. The link itself is new then. A directory gets a new change time when it is moved,
 * but also when a file is created in it. It is the same one as before if it was remembered, and if both of its times
 * are equal: only a new entry sets both.
 */
static void follow_way(struct record *record, const char *path, bool before, int depth)
{
    for (const char *end = path; *end;) {
        end += strspn(end, "/");
        end += strcspn(end, "/");
        char *part = keep_bytes(path, (size_t)(end - path));
        const char *name = base_name(part);
        struct stat status, above;
        if (!*name || strcmp(name, ".") == 0 || strcmp(name, "..") == 0 || !is_new(record, before ? 'B' : 'W', part) ||
            lstat(part, &status) != 0)
            continue;
        char *directory = directory_part(part);
        bool late = is_late(record, change_time(&status));
        if (S_ISLNK(status.st_mode)) {
            char target[4096];
            ssize_t length = readlink(part, target, sizeof target);
            if (length > 0 && length < (ssize_t)sizeof target && depth < 40)
                follow_way(record, joined(target[0] == '/' ? "" : directory, keep_bytes(target, (size_t)length), NULL),
                           before, depth + 1);
            else
                late = true;
            if (late && !before)
                record_change(record, part);
        } else if (S_ISDIR(status.st_mode)) {
            char *identity = formatted("D%s %ju %ju", part, (uintmax_t)status.st_dev, (uintmax_t)status.st_ino);
            if (before)
                set_add(&record->known, identity);
            else if (late && (!set_has(&record->known, identity) ||
                              compare_times(change_time(&status), modification_time(&status)) != 0) &&
                     (stat(*directory ? directory : ".", &above) != 0 || is_late(record, modification_time(&above))))
                record_change(record, part); /* a move changes the directory above, too */
        }
    }
}

void remember_way(struct record *record, const char *path)
{
    follow_way(record, path, true, 0);
}

static void check_age(struct record *record, const char *path, const struct stat *status)
{
    if (is_late(record, change_time(status)))
        record_change(record, path);
    follow_way(record, path, false, 0);
}

/* Something may have been removed: then the closest directory that is still there was changed. */
static void check_absence(struct record *record, const char *path)
{
    struct stat status;
    char *directory = directory_part(path);
    for (size_t length = strlen(directory); length > 1; length = strlen(directory)) {
        if (stat(directory, &status) == 0) {
            follow_way(record, directory, false, 0);
            break;
        }
        directory[length - 1] = '\0';
        directory = directory_part(directory);
    }
    if (stat(*directory ? directory : ".", &status) != 0 || is_late(record, modification_time(&status)))
        record_change(record, path);
}

static char *status_text(const struct stat *status)
{
    struct timespec changed = change_time(status), modified = modification_time(status);
    return formatted("%ju %ju %jd.%ld %jd.%ld", (uintmax_t)status->st_ino, (uintmax_t)status->st_size,
                     (intmax_t)modified.tv_sec, modified.tv_nsec, (intmax_t)changed.tv_sec, changed.tv_nsec);
}

enum file_type { TYPE_OTHER, TYPE_SHARED_LIBRARY, TYPE_THIN_ARCHIVE };

static enum file_type look_at_start(const char *path)
{
    static const char thin[] = "!<thin>\n";
    unsigned char head[18];
    int descriptor = open(path, O_RDONLY | O_CLOEXEC | O_NONBLOCK);
    if (descriptor < 0)
        return TYPE_OTHER;
    ssize_t got = read(descriptor, head, sizeof head);
    close(descriptor);
    if (got >= (ssize_t)sizeof thin - 1 && memcmp(head, thin, sizeof thin - 1) == 0)
        return TYPE_THIN_ARCHIVE;
    if (got != (ssize_t)sizeof head || memcmp(head, "\177ELF", 4) != 0)
        return TYPE_OTHER;
    int type = head[5] == 2 ? head[16] << 8 | head[17] : head[17] << 8 | head[16];
    return type == 3 /* ET_DYN */ ? TYPE_SHARED_LIBRARY : TYPE_OTHER;
}

void record_status(struct record *record, const char *path)
{
    if (!is_new(record, 'F', path))
        return;
    struct stat status;
    if (stat(path, &status) != 0) {
        record_obstacle(record, "cannot look at %s: %s", path, reason(errno));
        return;
    }
    check_age(record, path, &status);
    add_fact(record, FACT_STATUS, path, status_text(&status));
}

void record_file(struct record *record, const char *path)
{
    enum file_type type = look_at_start(path);
    if (type == TYPE_SHARED_LIBRARY) {
        /* The program loader reads these at every start, so their content plays no role for the stored program. */
        record_status(record, path);
        return;
    }
    if (type == TYPE_THIN_ARCHIVE)
        record_obstacle(record, "%s contains only the names of its object files", path);
    if (!is_new(record, 'F', path))
        return;
    char digest[DIGEST_TEXT];
    struct stat status;
    if (!digest_file(path, digest, &status)) {
        record_obstacle(record, "cannot read %s: %s", path, reason(errno));
        return;
    }
    check_age(record, path, &status);
    add_fact(record, FACT_CONTENT, path, keep_text(digest));
}

static char *program_text(const char *command)
{
    struct stat status;
    char *path = find_program(command);
    if (!path || stat(path, &status) != 0)
        return "";
    return joined(path, " ", status_text(&status), NULL);
}

void record_program(struct record *record, const char *command)
{
    struct stat status;
    if (!is_new(record, 'P', command))
        return;
    char *path = find_program(command);
    if (path && stat(path, &status) == 0)
        check_age(record, path, &status);
    add_fact(record, FACT_PROGRAM, command, program_text(command));
}

/* Why nothing can be found there. A header that is there but must not be read would be an error, not an absence. */
static const char *absence_text(int error)
{
    return error == ENOENT || error == ENOTDIR ? "" : formatted("%d", error);
}

void record_absence(struct record *record, const char *path)
{
    struct stat status;
    if (!is_new(record, 'A', path))
        return;
    if (stat(path, &status) != 0)
        add_fact(record, FACT_ABSENT, path, absence_text(errno));
    else if (S_ISDIR(status.st_mode))
        add_fact(record, FACT_NO_FILE, path, "");
    else
        check_age(record, path, &status); /* it may have come when the compiler had already looked there */
}

void record_existence(struct record *record, const char *path)
{
    struct stat status;
    if (!is_new(record, 'E', path))
        return;
    if (stat(path, &status) != 0 || S_ISDIR(status.st_mode)) {
        check_absence(record, path);
        record_absence(record, path);
        return;
    }
    check_age(record, path, &status);
    add_fact(record, FACT_PRESENT, path, "");
}

static bool is_true(const struct fact *fact)
{
    struct stat status;
    char digest[DIGEST_TEXT];
    switch (fact->kind) {
    case FACT_CONTENT:
        return digest_file(fact->path, digest, &status) && strcmp(digest, fact->state) == 0;
    case FACT_STATUS:
        return stat(fact->path, &status) == 0 && strcmp(status_text(&status), fact->state) == 0;
    case FACT_PROGRAM:
        return strcmp(program_text(fact->path), fact->state) == 0;
    case FACT_PRESENT:
        return stat(fact->path, &status) == 0 && !S_ISDIR(status.st_mode);
    case FACT_ABSENT:
        return stat(fact->path, &status) != 0 && strcmp(absence_text(errno), fact->state) == 0;
    case FACT_NO_FILE:
        return stat(fact->path, &status) == 0 ? S_ISDIR(status.st_mode) : !*absence_text(errno);
    }
    return false;
}

const char *broken_fact(const struct record *record)
{
    for (size_t i = 0; i < record->count; i++)
        if (!is_true(&record->fact[i]))
            return record->fact[i].path;
    return NULL;
}

/* ---- the file: fields "LENGTH:BYTES\n", the last one is the digest of everything before it ---- */

static void put(struct buffer *into, const char *bytes, size_t size)
{
    char length[32];
    snprintf(length, sizeof length, "%zu:", size);
    buffer_text(into, length);
    buffer_add(into, bytes, size);
    buffer_text(into, "\n");
}

static void put_text(struct buffer *into, const char *text)
{
    put(into, text, strlen(text));
}

void write_record(const struct record *record, struct buffer *into)
{
    put_text(into, title);
    put_text(into, record->directory);
    put_text(into, record->program);
    put_text(into, formatted("%zu", record->size));
    put_text(into, record->digest);
    put(into, record->messages.data ? record->messages.data : "", record->messages.size);
    put_text(into, formatted("%zu", record->count));
    for (size_t i = 0; i < record->count; i++) {
        const struct fact *fact = &record->fact[i];
        put_text(into, (char[]){(char)fact->kind, 0});
        put_text(into, fact->path);
        put_text(into, fact->state);
    }
    struct digest digest;
    char text[DIGEST_TEXT];
    digest_start(&digest);
    digest_add(&digest, into->data, into->size);
    digest_end(&digest, text);
    put_text(into, text);
}

struct reader {
    const char *next;
    size_t left;
};

static char *get(struct reader *reader, size_t *size)
{
    size_t length = 0, digits = 0;
    while (digits < reader->left && digits < 10 && reader->next[digits] >= '0' && reader->next[digits] <= '9')
        length = length * 10 + (size_t)(reader->next[digits++] - '0');
    if (!digits || digits == reader->left || reader->next[digits] != ':')
        return NULL;
    reader->next += digits + 1;
    reader->left -= digits + 1;
    if (reader->left < 1 || length > reader->left - 1 || reader->next[length] != '\n')
        return NULL;
    char *bytes = keep_bytes(reader->next, length);
    reader->next += length + 1;
    reader->left -= length + 1;
    if (size)
        *size = length;
    return bytes;
}

static bool get_number(struct reader *reader, size_t *number)
{
    char *text = get(reader, NULL);
    if (!text || !*text || text[strspn(text, "0123456789")] || strlen(text) > 18)
        return false;
    *number = (size_t)strtoull(text, NULL, 10);
    return true;
}

/* A name that stays in its directory. */
static bool is_simple_name(const char *name)
{
    return name && *name && !strchr(name, '/') && strcmp(name, ".") != 0 && strcmp(name, "..") != 0;
}

static bool get_head(struct record *record, struct reader *reader)
{
    char *start = get(reader, NULL);
    if (!start || strcmp(start, title) != 0)
        return false;
    record->directory = get(reader, NULL);
    record->program = record->directory ? get(reader, NULL) : NULL;
    return is_simple_name(record->directory) && is_simple_name(record->program) && get_number(reader, &record->size);
}

bool parse_record_head(struct record *record, const struct buffer *from)
{
    struct reader reader = {from->data ? from->data : "", from->size};
    *record = (struct record){0};
    return get_head(record, &reader);
}

bool parse_record(struct record *record, const struct buffer *from)
{
    enum { END = 3 + 64 + 1 }; /* "64:" digits "\n" */
    *record = (struct record){0};
    if (from->size < END)
        return false;
    struct digest digest;
    char text[DIGEST_TEXT];
    digest_start(&digest);
    digest_add(&digest, from->data, from->size - END);
    digest_end(&digest, text);
    const char *last = from->data + from->size - END;
    if (memcmp(last, "64:", 3) != 0 || memcmp(last + 3, text, 64) != 0 || last[END - 1] != '\n')
        return false;

    struct reader reader = {from->data, from->size - END};
    size_t count = 0;
    if (!get_head(record, &reader))
        return false;
    char *program_digest = get(&reader, NULL);
    if (!program_digest || strlen(program_digest) != sizeof record->digest - 1)
        return false;
    memcpy(record->digest, program_digest, sizeof record->digest);
    record->messages.data = get(&reader, &record->messages.size);
    if (!record->messages.data || !get_number(&reader, &count))
        return false;
    for (size_t i = 0; i < count; i++) {
        char *kind = get(&reader, NULL);
        char *path = kind ? get(&reader, NULL) : NULL;
        char *state = path ? get(&reader, NULL) : NULL;
        if (!state || strlen(kind) != 1)
            return false;
        add_fact(record, (enum fact_kind)kind[0], path, state);
    }
    return reader.left == 0;
}
