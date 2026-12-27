/* k2v - look at and change K2V configuration files from the command line. */
#define _POSIX_C_SOURCE 200809L
#include "k2v/k2v.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum { EXIT_GOOD = 0, EXIT_NEGATIVE = 1, EXIT_USAGE = 2, EXIT_FILE = 3 };

/* Settings are small. The limit is there for input that never ends. */
#define DEFAULT_MAX_SIZE "256"

static const char usage_text[] =
    "Usage: k2v [--strict] COMMAND [OPTION]... FILE [ARGUMENT]...\n"
    "\n"
    "Commands:\n"
    "  get FILE KEY               print a value; an array prints one item per line\n"
    "      --type TYPE            fail unless it is an int, float, bool, string or array\n"
    "      --default TEXT         print TEXT if the key is missing\n"
    "      --decode               replace \\\\ \\\" \\n \\r \\t by the characters meant\n"
    "  list FILE                  print all keys with kind and value\n"
    "      --json                 as JSON\n"
    "  check FILE                 report every problem as FILE:LINE:COLUMN: ...\n"
    "  set FILE KEY VALUE         set a key, keeping everything else in the file\n"
    "      --array                FILE KEY [ITEM]...: set an array\n"
    "      --encode               escape VALUE or ITEMs, so that any text is accepted\n"
    "      --create               start with an empty file if FILE does not exist\n"
    "  unset FILE KEY             remove a key and its repetitions\n"
    "  export FILE                print scalars as assignments for a POSIX shell\n"
    "      --decode               as for get\n"
    "\n"
    "Options:\n"
    "  --strict                   refuse files with a malformed line\n"
    "  --max-size MIB             refuse larger files; default " DEFAULT_MAX_SIZE ", 0: no limit\n"
    "  --help, --version          print this text or the version\n"
    "  --                         end of options, so that arguments may start with -\n"
    "\n"
    "FILE may be - for standard input, except in set and unset.\n"
    "\n"
    "Exit codes: 0 success; 1 key not found, value refused or not convertible,\n"
    "or check found an error; 2 wrong usage; 3 file not readable, not writable\n"
    "or malformed with --strict.\n";

typedef struct arguments {
    const char *command;
    char **operands; /* FILE and what follows it */
    int operand_count;
    const char *type, *fallback;
    size_t max_size;
    bool strict, json, decode, array, encode, create;
} arguments;

/* ---- Messages ---- */

static void message(const char *format, ...)
{
    va_list list;

    fputs("k2v: ", stderr);
    va_start(list, format);
    vfprintf(stderr, format, list);
    va_end(list);
    fputc('\n', stderr);
}

/* Keys can come from the file, so control characters are not passed on. */
static void key_message(const char *key, const char *text)
{
    fputs("k2v: ", stderr);
    for (; *key != '\0'; key++)
        fputc((unsigned char)*key < 0x20 || *key == 0x7F ? '?' : *key, stderr);
    fprintf(stderr, ": %s\n", text);
}

static bool colour_wanted(void)
{
    const char *off = getenv("NO_COLOR");

    return (off == NULL || off[0] == '\0') && isatty(STDERR_FILENO);
}

static void print_diagnostic(const char *file, const k2v_diagnostic *diagnostic)
{
    bool colour = colour_wanted();
    bool is_error = diagnostic->severity == K2V_ERROR;
    char text[128];

    k2v_diagnostic_text(diagnostic, text, sizeof text);
    fprintf(stderr, "%s:%zu:%zu: %s%s%s: %s\n", file, diagnostic->line, diagnostic->column,
            !colour ? "" : is_error ? "\033[1;31m" : "\033[1;33m", is_error ? "error" : "warning",
            colour ? "\033[0m" : "", text);
}

static int file_failure(const char *file, k2v_status status, int system_error)
{
    if (system_error == 0)
        message("%s: %s", file, k2v_status_text(status));
    else if (status == K2V_ERR_FILE_OPEN || status == K2V_ERR_FILE_READ ||
             status == K2V_ERR_FILE_WRITE)
        message("%s: %s: %s", file, k2v_status_text(status), strerror(system_error));
    else
        message("%s: %s", file, strerror(system_error)); /* it says all there is */
    return EXIT_FILE;
}

static int key_failure(const char *key, k2v_status status)
{
    key_message(key, k2v_status_text(status));
    return status == K2V_ERR_MEMORY ? EXIT_FILE : EXIT_NEGATIVE;
}

/* ---- Files ---- */

static int load(const arguments *args, k2v_doc **doc)
{
    const char *file = args->operands[0];
    k2v_options options = { .strict = args->strict, .max_size = args->max_size };
    k2v_error error;

    if (strcmp(file, "-") == 0)
        k2v_load_fd(STDIN_FILENO, &options, doc, &error);
    else
        k2v_load_file(file, &options, doc, &error);
    if (error.status == K2V_ERR_FILE_MISSING && args->create)
        error.status = k2v_new(&options, doc);
    if (error.status == K2V_OK)
        return EXIT_GOOD;
    if (error.status == K2V_ERR_SYNTAX) {
        print_diagnostic(file, &error.diagnostic);
        return EXIT_FILE;
    }
    if (error.status == K2V_ERR_SIZE) {
        message("%s: larger than %zu MiB, see --max-size", file, args->max_size >> 20);
        return EXIT_FILE;
    }
    return file_failure(file, error.status, error.system_error);
}

static int save(const arguments *args, const k2v_doc *doc)
{
    int system_error = 0;
    k2v_status status = k2v_save_file(doc, args->operands[0], &system_error);

    return status == K2V_OK ? EXIT_GOOD : file_failure(args->operands[0], status, system_error);
}

/* A missing key may be due to a malformed line. */
static void hint_at_errors(const char *file, const k2v_doc *doc)
{
    size_t errors = 0, i;
    k2v_diagnostic diagnostic;

    for (i = 0; k2v_diagnostic_at(doc, i, &diagnostic) == K2V_OK; i++)
        errors += diagnostic.severity == K2V_ERROR;
    if (errors > 0)
        message("%s: %zu malformed line%s ignored, see \"k2v check\"", file, errors,
                errors == 1 ? "" : "s");
}

/* ---- Output of values ---- */

/* Decodes in place; the result is never longer. */
static void put_text(const char *raw, size_t length, bool decode)
{
    if (decode) {
        size_t at = 0;

        while (at < length) {
            /* Pairs stay together in pieces that end after a whole pair. */
            size_t end = at + 1 + (raw[at] == '\\' && at + 1 < length);
            char piece[3];
            size_t made = k2v_decode(raw + at, end - at, piece, sizeof piece);

            fwrite(piece, 1, made, stdout);
            at = end;
        }
    } else {
        fwrite(raw, 1, length, stdout);
    }
}

/* Length of the valid UTF-8 sequence at s, or 0. */
static size_t utf8_length(const unsigned char *s, size_t left)
{
    unsigned long code;
    size_t length, i;

    if (s[0] < 0x80)
        return 1;
    if (s[0] >= 0xC2 && s[0] <= 0xDF)
        length = 2;
    else if ((s[0] & 0xF0) == 0xE0)
        length = 3;
    else if (s[0] >= 0xF0 && s[0] <= 0xF4)
        length = 4;
    else
        return 0;
    if (length > left)
        return 0;
    code = s[0] & (0xFFu >> (length + 1));
    for (i = 1; i < length; i++) {
        if ((s[i] & 0xC0) != 0x80)
            return 0;
        code = code << 6 | (s[i] & 0x3F);
    }
    if ((length == 3 && code < 0x800) || (length == 4 && code < 0x10000) || code > 0x10FFFF ||
        (code >= 0xD800 && code <= 0xDFFF))
        return 0;
    return length;
}

/* Returns false if bytes had to be replaced because they are not UTF-8. */
static bool put_json_string(const char *text)
{
    const unsigned char *s = (const unsigned char *)text;
    size_t left = strlen(text);
    bool exact = true;

    putchar('"');
    while (left > 0) {
        size_t length = utf8_length(s, left);

        if (length == 0) {
            fputs("\\ufffd", stdout);
            exact = false;
            length = 1;
        } else if (*s < 0x20 || *s == 0x7F) {
            printf("\\u%04x", *s);
        } else {
            if (*s == '"' || *s == '\\')
                putchar('\\');
            fwrite(s, 1, length, stdout);
        }
        s += length;
        left -= length;
    }
    putchar('"');
    return exact;
}

static void put_shell_string(const char *text, size_t length, bool decode)
{
    size_t start = 0, i;

    putchar('\'');
    for (i = 0; i <= length; i++) {
        /* An apostrophe is never part of an escape. */
        if (i == length || text[i] == '\'') {
            put_text(text + start, i - start, decode);
            if (i < length)
                fputs("'\\''", stdout);
            start = i + 1;
        }
    }
    putchar('\'');
}

/* ---- Commands ---- */

/* All items of an array in new memory. Asking for them one by one would look up
 * the key each time. */
static const char **get_items(const k2v_doc *doc, const char *key, size_t *count)
{
    const char **items = NULL;

    *count = 0;
    if (k2v_get_count(doc, key, count) == K2V_OK)
        items = calloc(*count + 1, sizeof *items);
    if (items == NULL) {
        message("%s", k2v_status_text(K2V_ERR_MEMORY));
        exit(EXIT_FILE);
    }
    k2v_get_strings(doc, key, items, *count, count);
    return items;
}

static k2v_status check_type(const k2v_doc *doc, const char *key, const char *type)
{
    const char *text;
    int64_t integer;
    double number;
    bool truth;
    size_t count;

    if (strcmp(type, "int") == 0)
        return k2v_get_int64(doc, key, &integer);
    if (strcmp(type, "float") == 0)
        return k2v_get_double(doc, key, &number);
    if (strcmp(type, "bool") == 0)
        return k2v_get_bool(doc, key, &truth);
    if (strcmp(type, "string") == 0)
        return k2v_get_string(doc, key, &text, NULL);
    return k2v_get_count(doc, key, &count);
}

static int command_get(const arguments *args)
{
    const char *key = args->operands[1], *text, **items;
    k2v_doc *doc;
    k2v_kind kind;
    k2v_status status = K2V_OK;
    size_t length, count, i;
    int code = load(args, &doc);

    if (code != EXIT_GOOD)
        return code;
    if (!k2v_has(doc, key) && args->fallback != NULL) {
        puts(args->fallback);
        k2v_doc_free(doc);
        return EXIT_GOOD;
    }
    if (args->type != NULL)
        status = check_type(doc, key, args->type);
    if (status == K2V_OK)
        status = k2v_get_kind(doc, key, &kind);
    if (status != K2V_OK) {
        code = key_failure(key, status);
        if (status == K2V_ERR_NO_KEY)
            hint_at_errors(args->operands[0], doc);
    } else if (kind == K2V_SCALAR) {
        k2v_get_string(doc, key, &text, &length);
        put_text(text, length, args->decode);
        putchar('\n');
    } else {
        items = get_items(doc, key, &count);
        for (i = 0; i < count; i++) {
            put_text(items[i], strlen(items[i]), args->decode);
            putchar('\n');
        }
        free(items);
    }
    k2v_doc_free(doc);
    return code;
}

static void list_as_text(const k2v_doc *doc)
{
    k2v_cursor cursor = K2V_CURSOR_INIT;
    k2v_entry entry;
    const char **items;
    size_t count, i;

    while (k2v_next(doc, &cursor, &entry)) {
        if (entry.kind == K2V_SCALAR) {
            printf("scalar %s=\"%s\"\n", entry.key, entry.value);
            continue;
        }
        printf("array %s=[", entry.key);
        items = get_items(doc, entry.key, &count);
        for (i = 0; i < count; i++)
            printf("%s\"%s\"", i == 0 ? "" : ",", items[i]);
        free(items);
        puts("]");
    }
}

static void list_as_json(const k2v_doc *doc)
{
    k2v_cursor cursor = K2V_CURSOR_INIT;
    k2v_entry entry;
    const char **items, *separator = "\n";
    bool exact;
    size_t count, i;

    putchar('[');
    while (k2v_next(doc, &cursor, &entry)) {
        printf("%s  {\"key\": ", separator);
        exact = put_json_string(entry.key);
        printf(", \"line\": %zu, \"kind\": ", entry.line);
        if (entry.kind == K2V_SCALAR) {
            fputs("\"scalar\", \"value\": ", stdout);
            exact = put_json_string(entry.value) && exact;
        } else {
            fputs("\"array\", \"value\": [", stdout);
            items = get_items(doc, entry.key, &count);
            for (i = 0; i < count; i++) {
                if (i > 0)
                    fputs(", ", stdout);
                exact = put_json_string(items[i]) && exact;
            }
            free(items);
            putchar(']');
        }
        fputs(exact ? "}" : ", \"exact\": false}", stdout);
        separator = ",\n";
    }
    puts("\n]");
}

static int command_list(const arguments *args)
{
    k2v_doc *doc;
    int code = load(args, &doc);

    if (code != EXIT_GOOD)
        return code;
    if (args->json)
        list_as_json(doc);
    else
        list_as_text(doc);
    k2v_doc_free(doc);
    return EXIT_GOOD;
}

static int command_check(const arguments *args)
{
    k2v_diagnostic diagnostic;
    k2v_doc *doc;
    size_t i;
    int code = load(args, &doc);

    if (code != EXIT_GOOD)
        return code;
    for (i = 0; k2v_diagnostic_at(doc, i, &diagnostic) == K2V_OK; i++) {
        print_diagnostic(args->operands[0], &diagnostic);
        if (diagnostic.severity == K2V_ERROR)
            code = EXIT_NEGATIVE;
    }
    k2v_doc_free(doc);
    return code;
}

/* Escapes the items in new memory. NULL if there is not enough. */
static char **encode_items(char **items, size_t count)
{
    char **encoded = calloc(count + 1, sizeof *encoded);
    size_t i;

    for (i = 0; encoded != NULL && i < count; i++) {
        size_t length = strlen(items[i]);
        size_t size = k2v_encode(items[i], length, NULL, 0) + 1;

        encoded[i] = malloc(size);
        if (encoded[i] == NULL) {
            while (i > 0)
                free(encoded[--i]);
            free(encoded);
            return NULL;
        }
        k2v_encode(items[i], length, encoded[i], size);
    }
    return encoded;
}

static int command_set(const arguments *args)
{
    const char *key = args->operands[1];
    char **items = args->operands + 2, **encoded = NULL;
    size_t count = (size_t)args->operand_count - 2, i;
    k2v_status status = K2V_OK;
    k2v_doc *doc;
    int code = load(args, &doc);

    if (code != EXIT_GOOD)
        return code;
    if (args->encode) {
        encoded = encode_items(items, count);
        if (encoded == NULL)
            status = K2V_ERR_MEMORY;
        items = encoded;
    }
    if (status == K2V_OK && args->array)
        status = k2v_set_strings(doc, key, (const char *const *)items, count);
    else if (status == K2V_OK)
        status = k2v_set_string(doc, key, items[0]);

    if (status == K2V_OK) {
        code = save(args, doc);
    } else {
        code = key_failure(key, status);
        if (status == K2V_ERR_BAD_TEXT)
            message("use --encode to store the text with escapes");
    }
    for (i = 0; encoded != NULL && i < count; i++)
        free(encoded[i]);
    free(encoded);
    k2v_doc_free(doc);
    return code;
}

static int command_unset(const arguments *args)
{
    k2v_doc *doc;
    k2v_status status;
    int code = load(args, &doc);

    if (code != EXIT_GOOD)
        return code;
    status = k2v_remove(doc, args->operands[1], NULL);
    code = status == K2V_OK ? save(args, doc) : key_failure(args->operands[1], status);
    k2v_doc_free(doc);
    return code;
}

static bool is_shell_name(const char *key)
{
    static const char letters[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_";

    if (key[0] == '\0' || strchr(letters, key[0]) == NULL)
        return false;
    for (; *key != '\0'; key++) {
        if (strchr(letters, *key) == NULL && (*key < '0' || *key > '9'))
            return false;
    }
    return true;
}

static int command_export(const arguments *args)
{
    k2v_cursor cursor = K2V_CURSOR_INIT;
    k2v_entry entry;
    k2v_doc *doc;
    int code = load(args, &doc);

    if (code != EXIT_GOOD)
        return code;
    /* All or nothing: a script must not run with half of its settings. */
    while (k2v_next(doc, &cursor, &entry)) {
        if (!is_shell_name(entry.key))
            key_message(entry.key, "not a name for a shell variable");
        else if (entry.kind == K2V_ARRAY)
            key_message(entry.key, "arrays cannot be exported");
        else
            continue;
        code = EXIT_NEGATIVE;
    }
    cursor = (k2v_cursor)K2V_CURSOR_INIT;
    while (code == EXIT_GOOD && k2v_next(doc, &cursor, &entry)) {
        printf("%s=", entry.key);
        put_shell_string(entry.value, strlen(entry.value), args->decode);
        putchar('\n');
    }
    k2v_doc_free(doc);
    return code;
}

/* ---- Command line ---- */

typedef struct command {
    const char *name;
    int (*run)(const arguments *args);
    int operands;        /* how many there must be */
    const char *options; /* what it accepts besides --strict and --max-size */
    bool writes;
} command;

static const command commands[] = {
    { "get", command_get, 2, " --type --default --decode ", false },
    { "list", command_list, 1, " --json ", false },
    { "check", command_check, 1, " ", false },
    { "set", command_set, 3, " --array --encode --create ", true },
    { "unset", command_unset, 2, " ", true },
    { "export", command_export, 1, " --decode ", false },
};

static const command *find_command(const char *name)
{
    size_t i;

    for (i = 0; i < sizeof commands / sizeof commands[0]; i++) {
        if (strcmp(commands[i].name, name) == 0)
            return &commands[i];
    }
    return NULL;
}

static int usage_error(const char *format, const char *detail)
{
    message(format, detail);
    fputs("Try \"k2v --help\".\n", stderr);
    return EXIT_USAGE;
}

static bool accepts(const command *command, const char *option)
{
    const char *found = strstr(command->options, option);

    return found != NULL && found[-1] == ' ' && found[strlen(option)] == ' ';
}

/* The value of "--name VALUE" or "--name=VALUE", or NULL if arg is not --name.
 * Sets *missing if there is no value. */
static const char *option_value(const char *name, char **argv, int argc, int *i, bool *missing)
{
    size_t length = strlen(name);

    if (strncmp(argv[*i], name, length) != 0)
        return NULL;
    if (argv[*i][length] == '=')
        return argv[*i] + length + 1;
    if (argv[*i][length] != '\0')
        return NULL;
    if (*i + 1 == argc) {
        *missing = true;
        return NULL;
    }
    return argv[++*i];
}

/* A number of MiB; 0 means no limit, also for the library. */
static bool read_max_size(const char *text, size_t *size)
{
    size_t number = 0;

    if (*text == '\0')
        return false;
    for (; *text != '\0'; text++) {
        if (*text < '0' || *text > '9' || number > (SIZE_MAX >> 20) / 10 - 1)
            return false;
        number = number * 10 + (size_t)(*text - '0');
    }
    *size = number << 20;
    return true;
}

static bool is_type(const char *type)
{
    static const char *const types[] = { "int", "float", "bool", "string", "array" };
    size_t i;

    for (i = 0; i < sizeof types / sizeof types[0]; i++) {
        if (strcmp(type, types[i]) == 0)
            return true;
    }
    return false;
}

static int parse_and_run(int argc, char **argv)
{
    arguments args = { 0 };
    const command *command = NULL;
    const char *used[8]; /* options to check once the command is known */
    size_t used_count = 0, u;
    bool options_ended = false;
    int kept = 0, i;

    read_max_size(DEFAULT_MAX_SIZE, &args.max_size);
    /* Operands are moved to the front of argv. */
    for (i = 1; i < argc; i++) {
        const char *arg = argv[i], *value, *name = NULL;
        bool missing = false;

        if (options_ended || arg[0] != '-' || arg[1] == '\0') {
            if (command == NULL) {
                command = find_command(arg);
                if (command == NULL)
                    return usage_error("unknown command \"%s\"", arg);
            } else {
                argv[kept++] = argv[i];
            }
            continue;
        }
        if (strcmp(arg, "--") == 0) {
            options_ended = true;
        } else if (strcmp(arg, "--help") == 0) {
            fputs(usage_text, stdout);
            return EXIT_GOOD;
        } else if (strcmp(arg, "--version") == 0) {
            printf("k2v %s\n", k2v_version());
            return EXIT_GOOD;
        } else if (strcmp(arg, "--strict") == 0) {
            args.strict = true;
        } else if (strcmp(arg, "--json") == 0) {
            args.json = true;
            name = "--json";
        } else if (strcmp(arg, "--decode") == 0) {
            args.decode = true;
            name = "--decode";
        } else if (strcmp(arg, "--array") == 0) {
            args.array = true;
            name = "--array";
        } else if (strcmp(arg, "--encode") == 0) {
            args.encode = true;
            name = "--encode";
        } else if (strcmp(arg, "--create") == 0) {
            args.create = true;
            name = "--create";
        } else if ((value = option_value("--type", argv, argc, &i, &missing)) != NULL) {
            if (!is_type(value))
                return usage_error("unknown type \"%s\"", value);
            args.type = value;
            name = "--type";
        } else if (!missing &&
                   (value = option_value("--default", argv, argc, &i, &missing)) != NULL) {
            args.fallback = value;
            name = "--default";
        } else if (!missing &&
                   (value = option_value("--max-size", argv, argc, &i, &missing)) != NULL) {
            if (!read_max_size(value, &args.max_size))
                return usage_error("--max-size takes a number of MiB, not \"%s\"", value);
        } else if (missing) {
            return usage_error("option %s needs a value", arg);
        } else {
            return usage_error("unknown option \"%s\"; write -- before arguments that start with -",
                               arg);
        }
        if (name != NULL) {
            for (u = 0; u < used_count && strcmp(used[u], name) != 0; u++)
                continue;
            if (u == used_count)
                used[used_count++] = name;
        }
    }

    if (command == NULL)
        return usage_error("%s", "no command given");
    for (u = 0; u < used_count; u++) {
        if (!accepts(command, used[u]))
            return usage_error("%s cannot be used with this command", used[u]);
    }
    args.operands = argv;
    args.operand_count = kept;
    if (args.array ? kept < 2 : kept != command->operands)
        return usage_error("wrong number of arguments for \"%s\"", command->name);
    if (command->writes && strcmp(argv[0], "-") == 0)
        return usage_error("%s", "standard input cannot be changed, name a file");
    return command->run(&args);
}

int main(int argc, char **argv)
{
    int code = parse_and_run(argc, argv);

    if (fflush(stdout) != 0 || ferror(stdout)) {
        message("cannot write to standard output");
        return EXIT_FILE;
    }
    return code;
}
