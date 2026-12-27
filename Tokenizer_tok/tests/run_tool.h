/* Runs a program and catches what it writes. */
#ifndef RUN_TOOL_H
#define RUN_TOOL_H

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

typedef struct tool_result {
    int code; /* exit code, -1 if it was ended by a signal */
    char *out, *err;
    size_t out_length;
} tool_result;

static const char *tool_path;

static inline void tool_die(const char *what)
{
    perror(what);
    exit(1);
}

static inline char *tool_read(const char *path, size_t *length)
{
    size_t capacity = 4096, used = 0, got;
    char *text = malloc(capacity);
    FILE *file = fopen(path, "rb");

    if (file == NULL || text == NULL)
        tool_die(path);
    while ((got = fread(text + used, 1, capacity - used - 1, file)) > 0) {
        used += got;
        if (capacity - used < 2 && (text = realloc(text, capacity *= 2)) == NULL)
            tool_die("memory");
    }
    fclose(file);
    text[used] = '\0';
    if (length != NULL)
        *length = used;
    return text;
}

static inline void tool_write(const char *path, const char *text, size_t length)
{
    FILE *file = fopen(path, "wb");

    if (file == NULL || fwrite(text, 1, length, file) != length || fclose(file) != 0)
        tool_die(path);
}

/* args ends with NULL and excludes the program name. input may be NULL.
 * stdout_path is for tests of failing output, otherwise NULL. */
static inline tool_result run_tool(const char *const *args, const char *input,
                                   const char *stdout_path)
{
    tool_result result = { -1, NULL, NULL, 0 };
    const char *argv[32];
    size_t count = 0;
    int status;
    pid_t child;

    argv[count++] = tool_path;
    while (args[count - 1] != NULL && count < 31) {
        argv[count] = args[count - 1];
        count++;
    }
    argv[count] = NULL;
    tool_write(".in", input == NULL ? "" : input, input == NULL ? 0 : strlen(input));
    tool_write(".out", "", 0);
    fflush(NULL);
    child = fork();
    if (child < 0)
        tool_die("fork");
    if (child == 0) {
        int in = open(".in", O_RDONLY);
        int out = open(stdout_path != NULL ? stdout_path : ".out", O_WRONLY | O_TRUNC);
        int err = open(".err", O_WRONLY | O_CREAT | O_TRUNC, 0600);

        if (in < 0 || out < 0 || err < 0 || dup2(in, 0) < 0 || dup2(out, 1) < 0 ||
            dup2(err, 2) < 0)
            _exit(99);
        execv(tool_path, (char *const *)argv);
        _exit(98);
    }
    if (waitpid(child, &status, 0) != child)
        tool_die("waitpid");
    if (WIFEXITED(status))
        result.code = WEXITSTATUS(status);
    result.out = tool_read(".out", &result.out_length);
    result.err = tool_read(".err", NULL);
    return result;
}

static inline void tool_result_free(tool_result *result)
{
    free(result->out);
    free(result->err);
}

/* Tests run in a directory of their own, which is removed at the end. */
static char tool_folder[] = "tool-test-XXXXXX";

static inline void tool_start(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: %s TOOL\n", argv[0]);
        exit(2);
    }
    tool_path = realpath(argv[1], NULL);
    if (tool_path == NULL)
        tool_die(argv[1]);
    if (mkdtemp(tool_folder) == NULL || chdir(tool_folder) != 0)
        tool_die(tool_folder);
}

static inline void tool_finish(void)
{
    unlink(".in");
    unlink(".out");
    unlink(".err");
    if (chdir("..") != 0 || rmdir(tool_folder) != 0)
        tool_die(tool_folder);
    free((char *)tool_path);
}

#endif
