#include "store.h"
#include "digest.h"
#include "place.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pwd.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <unistd.h>

enum { DEFAULT_LIMIT = 5120, RECORD_LIMIT = 256 << 20, HEAD_SIZE = 1024 };

unsigned long long store_limit(void)
{
    const char *text = getenv("C_CACHE_SIZE");
    if (!text || !*text)
        return DEFAULT_LIMIT;
    unsigned long long value = 0;
    for (const char *next = text; *next; next++) {
        if (*next < '0' || *next > '9') {
            warn("C_CACHE_SIZE is not a whole number of KB: '%s'; using %d", text, DEFAULT_LIMIT);
            return DEFAULT_LIMIT;
        }
        if (value < UINT64_MAX / 1024 / 16)
            value = value * 10 + (unsigned long long)(*next - '0');
    }
    return value;
}

/* ---- the place ---- */

static bool make_directories(char *path)
{
    for (char *slash = strchr(path + 1, '/'); slash; slash = strchr(slash + 1, '/')) {
        *slash = '\0';
        bool good = mkdir(path, 0700) == 0;
        int error = errno;
        /* On a read-only disk the error is not EEXIST even if the directory is there. */
        good |= exists(path);
        *slash = '/';
        errno = error;
        if (!good)
            return false;
    }
    return mkdir(path, 0700) == 0 || errno == EEXIST;
}

static bool can_create(const char *path)
{
    char *directory = keep_text(path);
    while (!exists(directory)) {
        char *slash = strrchr(directory, '/');
        if (!slash)
            directory = keep_text(".");
        else
            slash[slash == directory] = '\0';
    }
    return access(directory, W_OK | X_OK) == 0;
}

static const char *open_store_in(struct store *store, const char *cache, bool create)
{
    /* With the user in the name, one C_CACHE_PATH can serve several users. */
    char *directory = in_directory(cache, formatted("programs-v1-%ju", (uintmax_t)geteuid()));
    struct stat status;
    if (lstat(directory, &status) != 0) {
        /* Nothing is created in a directory of somebody else, not even by root. */
        const char *why = why_untrusted_above(directory);
        if (why)
            return why;
        if (!create) {
            store->directory = directory;
            return can_create(directory) ? NULL : formatted("cannot create %s: %s", directory, reason(errno));
        }
        if (!make_directories(directory))
            return formatted("cannot create %s: %s", directory, reason(errno));
        if (lstat(directory, &status) != 0)
            return formatted("%s: %s", directory, reason(errno));
    }
    if (!S_ISDIR(status.st_mode))
        return formatted("%s is not a directory", directory);
    const char *why = why_untrusted(directory);
    if (why)
        return why;
    char *real = realpath(directory, NULL);
    if (!real)
        return formatted("%s: %s", directory, reason(errno));
    store->directory = keep_text(real);
    free(real);

    char *lock = in_directory(store->directory, "lock");
    store->lock = open(lock, O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (store->lock < 0)
        store->lock = open(lock, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    /* Without write permission programs can still be found. */
    if (store->lock < 0 && errno != EROFS && errno != EACCES)
        return formatted("cannot open %s: %s", lock, reason(errno));
    return NULL;
}

static bool is_directory(const char *path)
{
    struct stat status;
    return path && is_absolute(path) && stat(path, &status) == 0 && S_ISDIR(status.st_mode);
}

const char *open_store(struct store *store, bool create)
{
    *store = (struct store){.lock = -1};
    const char *chosen = getenv("C_CACHE_PATH");
    if (chosen && *chosen)
        return open_store_in(store, chosen, create);

    struct list places = {0};
    const char *cache = getenv("XDG_CACHE_HOME"), *home = getenv("HOME");
    if (cache && is_absolute(cache))
        list_add(&places, in_directory(cache, "c"));
    if (is_directory(home))
        list_add(&places, in_directory(home, ".cache/c"));
    /* HOME may be missing, or still be that of the caller of sudo. */
    const struct passwd *user = getpwuid(geteuid());
    if (user && is_directory(user->pw_dir) && !(home && strcmp(home, user->pw_dir) == 0))
        list_add(&places, in_directory(keep_text(user->pw_dir), ".cache/c"));
    const char *temporary = getenv("TMPDIR");
    char *own = formatted("c-%ju", (uintmax_t)geteuid());
    if (is_directory(temporary))
        list_add(&places, in_directory(temporary, own));
    list_add(&places, in_directory("/tmp", own));

    const char *first_reason = NULL;
    for (size_t i = 0; i < places.count; i++) {
        const char *why = open_store_in(store, places.item[i], create);
        if (!why)
            return NULL;
        if (create)
            note("no cache in %s: %s", places.item[i], why);
        if (!first_reason)
            first_reason = why;
    }
    return first_reason;
}

/* ---- locks ---- */

static bool take_lock(const struct store *store, int kind, int milliseconds)
{
    if (store->lock < 0)
        return false;
    for (int waited = 0;; waited += 5) {
        if (flock(store->lock, kind | LOCK_NB) == 0)
            return true;
        if ((errno != EWOULDBLOCK && errno != EINTR) || waited >= milliseconds)
            return false;
        nanosleep(&(struct timespec){0, 5000000}, NULL);
    }
}

void release_store(struct store *store)
{
    if (store->lock >= 0)
        flock(store->lock, LOCK_UN);
}

/* ---- looking at the files ---- */

static bool is_hexadecimal(const char *text, size_t length)
{
    return strspn(text, "0123456789abcdef") >= length;
}

enum entry_kind { ENTRY_FOREIGN, ENTRY_RECORD, ENTRY_DIRECTORY, ENTRY_DRAFT };

/* Only names that this program gives are ever touched. */
static enum entry_kind classify_entry(const char *name)
{
    if (strlen(name) < KEY_LENGTH + 4 || !is_hexadecimal(name, KEY_LENGTH))
        return ENTRY_FOREIGN;
    const char *rest = name + KEY_LENGTH;
    if (strcmp(rest, ".rec") == 0)
        return ENTRY_RECORD;
    if (strlen(rest) != 7)
        return ENTRY_FOREIGN;
    return rest[0] == '-' ? ENTRY_DIRECTORY : rest[0] == '.' ? ENTRY_DRAFT : ENTRY_FOREIGN;
}

struct stored {
    char *record;               /* path, null for a directory without a record */
    char *directory;            /* path, null for a record without a directory */
    char *program;              /* path */
    unsigned long long bytes;
    struct timespec used;
};

struct inventory {
    struct stored *item;
    size_t count;
    size_t room;
};

static struct stored *add_stored(struct inventory *inventory)
{
    if (inventory->count == inventory->room) {
        size_t room = inventory->room ? inventory->room * 2 : 64;
        struct stored *larger = keep(room * sizeof *larger);
        if (inventory->count)
            memcpy(larger, inventory->item, inventory->count * sizeof *larger);
        inventory->item = larger;
        inventory->room = room;
    }
    struct stored *stored = &inventory->item[inventory->count++];
    *stored = (struct stored){0};
    return stored;
}

static bool read_head(const char *path, struct record *record)
{
    struct buffer head = {0};
    int descriptor = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (descriptor < 0)
        return false;
    char bytes[HEAD_SIZE];
    ssize_t got = read(descriptor, bytes, sizeof bytes);
    close(descriptor);
    if (got > 0)
        buffer_add(&head, bytes, (size_t)got);
    return parse_record_head(record, &head);
}

/* The first file in a directory. This program puts only one there. */
static char *first_file(const char *directory)
{
    DIR *stream = opendir(directory);
    if (!stream)
        return NULL;
    char *path = NULL;
    struct dirent *entry;
    while (!path && (entry = readdir(stream)))
        if (strcmp(entry->d_name, ".") != 0 && strcmp(entry->d_name, "..") != 0)
            path = in_directory(directory, entry->d_name);
    closedir(stream);
    return path;
}

static void take_inventory(const struct store *store, struct inventory *inventory, struct list *drafts)
{
    DIR *stream = opendir(store->directory);
    if (!stream)
        return;
    struct list directories = {0};
    struct set claimed = {0};
    struct dirent *entry;
    while ((entry = readdir(stream))) {
        enum entry_kind kind = classify_entry(entry->d_name);
        char *path = in_directory(store->directory, entry->d_name);
        if (kind == ENTRY_DRAFT)
            list_add(drafts, path);
        else if (kind == ENTRY_DIRECTORY)
            list_add(&directories, path);
        if (kind != ENTRY_RECORD)
            continue;

        struct stored *stored = add_stored(inventory);
        struct record record;
        struct stat status;
        stored->record = path;
        if (lstat(path, &status) == 0) {
            stored->bytes = (unsigned long long)status.st_size;
            stored->used = modification_time(&status);
        }
        if (!read_head(path, &record) || classify_entry(record.directory) != ENTRY_DIRECTORY ||
            strncmp(record.directory, entry->d_name, KEY_LENGTH) != 0)
            continue;
        char *directory = in_directory(store->directory, record.directory);
        char *program = in_directory(directory, record.program);
        if (lstat(program, &status) != 0)
            continue;
        stored->directory = directory;
        stored->program = program;
        stored->bytes += (unsigned long long)status.st_size;
        set_add(&claimed, directory);
    }
    closedir(stream);
    for (size_t i = 0; i < directories.count; i++) {
        if (set_has(&claimed, directories.item[i]))
            continue;
        struct stored *stored = add_stored(inventory);
        struct stat status;
        stored->directory = keep_text(directories.item[i]);
        stored->program = first_file(stored->directory);
        if (stored->program && lstat(stored->program, &status) == 0)
            stored->bytes = (unsigned long long)status.st_size;
    }
}

/* A program file that a process executes cannot be opened for writing. */
static bool is_running(const char *program)
{
    int descriptor = program ? open(program, O_WRONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK) : -1;
    if (descriptor >= 0)
        close(descriptor);
    return program && descriptor < 0 && errno == ETXTBSY;
}

/* The record goes first: without it nobody looks for the program. */
static bool remove_entry(const struct stored *stored)
{
    if (stored->record && unlink(stored->record) != 0 && errno != ENOENT)
        return false;
    return !stored->directory || remove_tree(stored->directory);
}

static int compare_use(const void *a, const void *b)
{
    return compare_times(((const struct stored *)a)->used, ((const struct stored *)b)->used);
}

/* Makes room for a new program. The caller holds the lock alone. */
static void clean_store(const struct store *store, unsigned long long wanted)
{
    struct inventory inventory = {0};
    struct list drafts = {0};
    take_inventory(store, &inventory, &drafts);
    for (size_t i = 0; i < drafts.count; i++)
        unlink(drafts.item[i]);

    unsigned long long total = wanted;
    if (inventory.count > 1)
        qsort(inventory.item, inventory.count, sizeof *inventory.item, compare_use);
    for (size_t i = 0; i < inventory.count; i++) {
        struct stored *stored = &inventory.item[i];
        bool complete = stored->record && stored->directory;
        if (!complete && !is_running(stored->program) && remove_entry(stored))
            stored->bytes = 0;
        total += stored->bytes;
    }
    for (size_t i = 0; i < inventory.count && total > store->limit; i++) {
        struct stored *stored = &inventory.item[i];
        if (stored->bytes && !is_running(stored->program) && remove_entry(stored)) {
            note("removed from the cache: %s", stored->program ? base_name(stored->program) : stored->record);
            total -= stored->bytes;
        }
    }
}

struct store_summary summarize_store(struct store *store)
{
    struct inventory inventory = {0};
    struct list drafts = {0};
    struct store_summary summary = {0, 0};
    take_inventory(store, &inventory, &drafts);
    for (size_t i = 0; i < inventory.count; i++) {
        summary.programs += inventory.item[i].record && inventory.item[i].directory;
        summary.bytes += inventory.item[i].bytes;
    }
    return summary;
}

size_t clear_store(struct store *store)
{
    struct inventory inventory = {0};
    struct list drafts = {0};
    size_t removed = 0;
    if (!exists(store->directory))
        return 0;
    if (store->lock < 0)
        fail("the cache in %s cannot be changed: %s", store->directory, reason(access(store->directory, W_OK) == 0 ? EACCES : errno));
    if (!take_lock(store, LOCK_EX, 5000))
        fail("the cache in %s cannot be locked, another call is using it", store->directory);
    take_inventory(store, &inventory, &drafts);
    for (size_t i = 0; i < drafts.count; i++)
        unlink(drafts.item[i]);
    for (size_t i = 0; i < inventory.count; i++) {
        struct stored *stored = &inventory.item[i];
        if (!remove_entry(stored))
            warn("cannot remove %s: %s", stored->record ? stored->record : stored->directory, reason(errno));
        else if (stored->record && stored->directory)
            removed++;
    }
    return removed;
}

/* ---- finding and adding ---- */

static bool is_safe_file(const char *path, mode_t type)
{
    struct stat status;
    return lstat(path, &status) == 0 && (status.st_mode & S_IFMT) == type && !(status.st_mode & (S_IWGRP | S_IWOTH)) &&
           (status.st_uid == geteuid() || status.st_uid == 0);
}

static char *record_path(const struct store *store, const char *key)
{
    return in_directory(store->directory, joined(key, ".rec", NULL));
}

static char *find_locked(const char *path, const struct store *store, struct record *record)
{
    struct buffer content = {0};
    if (!is_safe_file(path, S_IFREG) || !read_file(path, RECORD_LIMIT, &content) || !parse_record(record, &content)) {
        note("the record in the cache is damaged");
        return NULL;
    }
    char *directory = in_directory(store->directory, record->directory);
    char *program = in_directory(directory, record->program);
    char digest[DIGEST_TEXT];
    struct stat status;
    if (!is_safe_file(directory, S_IFDIR) || !is_safe_file(program, S_IFREG) || !record->size ||
        !digest_file(program, digest, &status) || (size_t)status.st_size != record->size ||
        strcmp(digest, record->digest) != 0) {
        note("the program in the cache is damaged");
        return NULL;
    }
    const char *broken = broken_fact(record);
    if (broken) {
        note("not up to date: %s", broken);
        return NULL;
    }
    utimensat(AT_FDCWD, path, NULL, AT_SYMLINK_NOFOLLOW); /* the time of the last use */
    return program;
}

char *find_stored(struct store *store, const char *key, struct record *record)
{
    char *path = record_path(store, key);
    if (!exists(path)) {
        note("not in the cache yet");
        return NULL;
    }
    take_lock(store, LOCK_SH, 2000);
    char *program = find_locked(path, store, record);
    if (!program)
        release_store(store); /* compiling may take long */
    return program;
}

static bool copy_file(const char *from, const char *to, mode_t mode)
{
    int source = open(from, O_RDONLY | O_CLOEXEC);
    if (source < 0)
        return false;
    int target = open(to, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, mode);
    bool good = target >= 0;
    static char piece[1 << 16];
    while (good) {
        ssize_t got = read(source, piece, sizeof piece);
        if (got == 0)
            break;
        good = got < 0 ? errno == EINTR : write_all(target, piece, (size_t)got);
    }
    int error = errno;
    if (target >= 0 && close(target) != 0 && good) {
        error = errno;
        good = false;
    }
    close(source);
    errno = error;
    return good;
}

static bool write_draft(char *path, const struct buffer *content)
{
    int descriptor = mkstemp(path);
    if (descriptor < 0)
        return false;
    fcntl(descriptor, F_SETFD, FD_CLOEXEC);
    bool good = write_all(descriptor, content->data, content->size);
    int error = errno;
    if (close(descriptor) != 0 && good) {
        error = errno;
        good = false;
    }
    if (!good)
        unlink(path);
    errno = error;
    return good;
}

char *add_to_store(struct store *store, const char *key, struct record *record, const char *program)
{
    static const char slow[] = "it will be compiled again next time";
    char *directory = in_directory(store->directory, joined(key, "-XXXXXX", NULL));
    char *draft = in_directory(store->directory, joined(key, ".XXXXXX", NULL));
    char *final = record_path(store, key);

    /* The names of the pattern have the same length as the names that come out of it. */
    record->directory = keep_text(base_name(directory));
    record->program = keep_text(base_name(program));
    struct buffer content = {0};
    write_record(record, &content);
    if (record->size + content.size > store->limit) {
        note("not stored: larger than the whole cache may be");
        return NULL;
    }

    /* Alone if possible, to make room; together with others otherwise, then the next call makes room. */
    bool alone = take_lock(store, LOCK_EX, 200);
    if (alone)
        clean_store(store, record->size + content.size);
    else
        take_lock(store, LOCK_SH, 2000);

    struct record old;
    bool replaces = read_head(final, &old) && classify_entry(old.directory) == ENTRY_DIRECTORY;
    if (!mkdtemp(directory)) {
        warn("the cache in %s cannot be written: %s; %s", store->directory, reason(errno), slow);
        return NULL;
    }
    record->directory = keep_text(base_name(directory));
    char *copy = in_directory(directory, record->program);
    bool good = copy_file(program, copy, 0700);
    if (good) {
        content = (struct buffer){0};
        write_record(record, &content);
        good = write_draft(draft, &content);
    }
    if (good && rename(draft, final) != 0) {
        good = false;
        unlink(draft);
    }
    if (!good) {
        warn("the cache in %s cannot be written: %s; %s", store->directory, reason(errno), slow);
        remove_tree(directory);
        return NULL;
    }
    if (access(copy, X_OK) != 0) {
        warn("programs in %s cannot be started: %s; %s", store->directory, reason(errno), slow);
        unlink(final);
        remove_tree(directory);
        return NULL;
    }
    if (replaces && alone) { /* otherwise a later cleaning finds it */
        char *before = in_directory(store->directory, old.directory);
        if (!is_running(in_directory(before, old.program)))
            remove_tree(before);
    }
    return copy;
}
