#include "build.h"
#include "digest.h"
#include "makefile.h"
#include "options.h"
#include "process.h"
#include "words.h"

#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

enum { TEXT_LIMIT = 64 << 20 };

enum family { FAMILY_GNU, FAMILY_CLANG, FAMILY_TINY, FAMILY_OTHER };

struct build {
    const struct request *request;
    const struct place *place;
    struct record *record;
    enum family family;
    int version;                    /* major version of GCC or Clang */
    struct list system_directories; /* filled in only when needed */
    bool asked_for_directories;
    bool directories_known;

    struct item *option;            /* all options, first those behind the name of the compiler in CC or CXX */
    size_t options;

    struct list source_directories; /* of all sources, "" for a plain name */
    struct list user_directories;   /* in which headers may be found before those of the system */
    struct set user_set;
};

static bool is_linker_word(const struct build *build, const struct item *item)
{
    /* GCC decides about position independent code by looking at some of these, so it gets them all. */
    return item->link_only && build->family != FAMILY_GNU;
}

/* A file name that a compiler would take for something else needs help. */
static bool looks_special(const char *name)
{
    return name[0] == '-' || name[0] == '@';
}

static const char *plain_file(const char *name)
{
    return looks_special(name) ? joined("./", name, NULL) : name;
}

static char *file_in_place(const struct build *build, const char *name)
{
    return in_directory(build->place->path, name);
}

static void write_file(const char *path, const void *bytes, size_t size)
{
    int descriptor = open(path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (descriptor < 0 || !write_all(descriptor, bytes, size) || close(descriptor) != 0)
        fail("cannot write %s: %s", path, reason(errno));
}

static void collect_options(struct build *build)
{
    const struct request *request = build->request;
    const struct list *compiler = &request->compiler;
    build->option = keep((compiler->count + request->count) * sizeof *build->option);
    for (size_t i = 1; i < compiler->count; i++) {
        const char *text = compiler->item[i];
        if (text[0] != '-' && text[0] != '@')
            continue; /* the compiler itself, behind the name of a wrapper */
        struct option option = classify_option(text);
        struct item *item = &build->option[build->options++];
        *item = (struct item){.kind = ITEM_OPTION, .text = text, .link_only = option.use == USE_LINK};
        if (option.separate && i + 1 < compiler->count)
            item->value = compiler->item[++i];
    }
    for (size_t i = 0; i < request->count; i++)
        if (request->item[i].kind == ITEM_OPTION)
            build->option[build->options++] = request->item[i];
}

/* The value of the option if it is this one: "-I dir" and "-Idir" are the same, as "--name dir" and "--name=dir". Null if
   it is another one. */
static const char *value_of(const struct item *option, const char *name)
{
    if (!starts_with(option->text, name))
        return NULL;
    const char *rest = option->text + strlen(name);
    if (name[1] == '-' && *rest == '=')
        rest++;
    return *rest ? rest : option->value;
}

static bool run_quietly(const struct build *build, const struct list *command, struct buffer *output, struct buffer *messages)
{
    struct run run = {.command = command, .executable = build->request->executable, .silent = true,
                      .temporary = build->place->path, .output = output, .messages = messages};
    return run_command(&run);
}

/* ---- questions to the compiler ---- */

static void find_family(struct build *build)
{
    static const char question[] = "#if defined __TINYC__\n"
                                   "c_family tiny 0\n"
                                   "#elif defined __clang__\n"
                                   "c_family clang __clang_major__\n"
                                   "#elif defined __GNUC__\n"
                                   "c_family gnu __GNUC__\n"
                                   "#endif\n";
    char *file = file_in_place(build, build->request->cxx ? "question.cc" : "question.c");
    write_file(file, question, sizeof question - 1);
    struct list command = {0};
    list_add_all(&command, &build->request->compiler);
    list_add(&command, "-E");
    list_add(&command, file);
    struct buffer answer = {0};
    build->family = FAMILY_OTHER;
    if (!run_quietly(build, &command, &answer, NULL) || !answer.data)
        return;
    const char *found = strstr(answer.data, "\nc_family ");
    if (!found)
        return;
    found += strlen("\nc_family ");
    build->family = starts_with(found, "gnu") ? FAMILY_GNU : starts_with(found, "clang") ? FAMILY_CLANG : FAMILY_TINY;
    build->version = atoi(found + strcspn(found, " "));
}

/* The directories of the system headers, from the text that the compiler prints about them. */
static bool find_system_directories(struct build *build)
{
    if (build->asked_for_directories)
        return build->directories_known;
    build->asked_for_directories = true;

    struct list command = {0};
    struct buffer output = {0}, messages = {0};
    list_add_all(&command, &build->request->compiler);
    const char *start = "\n#include <...>", *end = "\nEnd of search list";
    if (build->family == FAMILY_TINY) {
        list_add(&command, "-vv");
        start = "\ninclude:";
        end = "\nlibraries:";
    } else {
        for (size_t i = 0; i < build->request->count; i++) {
            const struct item *item = &build->request->item[i];
            if (item->kind != ITEM_OPTION || is_linker_word(build, item))
                continue;
            list_add(&command, item->text);
            if (item->value)
                list_add(&command, item->value);
        }
        const char *const rest[] = {"-E", "-v", "-x", build->request->cxx ? "c++" : "c", "/dev/null"};
        for (size_t i = 0; i < sizeof rest / sizeof *rest; i++)
            list_add(&command, rest[i]);
    }
    run_quietly(build, &command, &output, &messages);
    buffer_add(&messages, output.data ? output.data : "", output.size);

    const char *line = messages.data ? strstr(messages.data, start) : NULL;
    const char *last = line ? strstr(line, end) : NULL;
    if (!last)
        return false;
    for (line = strchr(line + 1, '\n'); line && line < last; line = strchr(line + 1, '\n')) {
        const char *text = line + 1 + strspn(line + 1, " \t");
        if (text < last)
            list_add(&build->system_directories, keep_bytes(text, strcspn(text, "\n")));
    }
    build->directories_known = build->system_directories.count > 0;
    return build->directories_known;
}

/* The helpers of the compiler: a new version of one of them makes a new program. */
static void record_helpers(struct build *build)
{
    struct list names = {0}, places = {0}, question = {0};
    if (build->family != FAMILY_GNU && build->family != FAMILY_CLANG)
        return;
    bool assembler = build->family == FAMILY_GNU;
    const char *linker = "ld";
    list_add_all(&question, &build->request->compiler);
    for (size_t i = 0; i < build->options; i++) {
        const struct item *option = &build->option[i];
        const char *place = value_of(option, "-B"), *name = value_of(option, "-fuse-ld=");
        if (name)
            linker = joined("ld.", name, NULL);
        assembler |= strcmp(option->text, "-fno-integrated-as") == 0;
        if (place) {
            list_add(&question, joined("-B", place, NULL));
            list_add(&places, place);
        }
    }
    const char *value = getenv("COMPILER_PATH");
    while (value && *value) {
        size_t length = strcspn(value, ":");
        list_add(&places, length ? keep_bytes(value, length) : ".");
        value += length + (value[length] == ':');
    }
    if (build->family == FAMILY_GNU)
        list_add(&names, build->request->cxx ? "cc1plus" : "cc1");
    if (assembler)
        list_add(&names, "as");
    list_add(&names, linker);
    for (size_t i = 0; i < names.count; i++) {
        for (size_t k = 0; k < places.count; k++)
            record_absence(build->record, in_directory(places.item[k], names.item[i]));
        struct list command = {0};
        struct buffer answer = {0};
        list_add_all(&command, &question);
        list_add(&command, joined("-print-prog-name=", names.item[i], NULL));
        if (!run_quietly(build, &command, &answer, NULL) || !answer.size)
            continue;
        answer.data[strcspn(answer.data, "\n")] = '\0';
        if (is_absolute(answer.data) && exists(answer.data))
            record_status(build->record, answer.data);
        else
            record_program(build->record, answer.data);
    }
}

/* ---- compiling one source ---- */

/* A file name as a string literal of the preprocessor. */
static char *literal(const char *name)
{
    struct buffer text = {0};
    buffer_text(&text, "\"");
    for (; *name; name++) {
        unsigned char character = (unsigned char)*name;
        if (character == '"' || character == '\\') {
            buffer_text(&text, "\\");
            buffer_add(&text, name, 1);
        } else if (iscntrl(character)) {
            char octal[] = {'\\', (char)('0' + (character >> 6)), (char)('0' + (character >> 3 & 7)),
                            (char)('0' + (character & 7)), 0};
            buffer_text(&text, octal);
        } else {
            buffer_add(&text, name, 1);
        }
    }
    buffer_text(&text, "\"");
    return text.data;
}

/*
 * The compiler can read most files itself. A copy is needed if the first line is not C, if the name looks like an
 * option, or if the file can be read only once.
 */
static bool needs_copy(const struct build *build, const struct item *source)
{
    if (source->irregular || looks_special(source->text))
        return true;
    /* TCC leaves out the first line itself, but does not know a byte order mark. */
    if (build->family == FAMILY_TINY)
        return source->has_mark;
    /* For the assembler proper the first line is a comment. */
    return source->has_first_line && !ends_with(source->text, ".s");
}

/* The copy tells the compiler the real name and line. Line N of the file is still line N of the copy. */
static void write_copy(const struct item *source, const char *path)
{
    struct buffer text = source->content;
    if (!source->irregular && !read_file(source->text, TEXT_LIMIT, &text))
        fail("cannot read %s: %s", source->text, reason(errno));
    const char *start = text.data ? text.data : "";
    size_t size = text.size;
    if (size >= 3 && memcmp(start, "\xef\xbb\xbf", 3) == 0) {
        start += 3;
        size -= 3;
    }
    bool preprocessed = !source->language && (ends_with(source->text, "i"));
    const char *directive = preprocessed ? "# " : "#line ";
    struct buffer copy = {0};
    if (size >= 2 && start[0] == '#' && start[1] == '!') {
        const char *end = memchr(start, '\n', size);
        size_t line = end ? (size_t)(end - start) + 1 : size;
        start += line;
        size -= line;
        buffer_text(&copy, joined(directive, "2 ", literal(source->text), "\n", NULL));
    } else {
        buffer_text(&copy, joined(directive, "1 ", literal(source->text), "\n", NULL));
    }
    buffer_add(&copy, start, size);
    write_file(path, copy.data, copy.size);
}

static char *without_slash(const char *directory)
{
    size_t length = strlen(directory);
    while (length > 1 && directory[length - 1] == '/')
        length--;
    return length ? keep_bytes(directory, length) : ".";
}

/* The next directory of a variable like CPATH, null at its end. An empty one means the current directory. */
static const char *next_directory(const char **value)
{
    if (!*value || !**value)
        return NULL;
    size_t length = strcspn(*value, ":");
    const char *directory = length ? keep_bytes(*value, length) : ".";
    *value += length + ((*value)[length] == ':');
    return directory;
}

static bool is_same_directory(const char *one, const char *other)
{
    struct stat first, second;
    return stat(one, &first) == 0 && stat(other, &second) == 0 && first.st_dev == second.st_dev && first.st_ino == second.st_ino;
}

/* Whether the user has already given this directory a place in front of those of the system. */
static bool has_a_place(const struct build *build, const char *directory)
{
    static const char *const names[] = {"-I", "-iquote", "--include-directory"};
    for (size_t i = 0; i < build->options; i++)
        for (size_t k = 0; k < sizeof names / sizeof *names; k++) {
            const char *value = value_of(&build->option[i], names[k]);
            if (value && is_same_directory(value, directory))
                return true;
        }
    const char *variable = getenv("CPATH"), *value;
    while ((value = next_directory(&variable)))
        if (is_same_directory(value, directory))
            return true;
    return false;
}

/*
 * Directories that the compiler does not search by itself, behind all others: those of the other sources, and ".". GCC and
 * Clang search a directory that is named twice, for example with -I and -idirafter, only at the later place.
 */
static void add_last_directories(struct build *build, struct list *command, const char *own)
{
    struct list last = {0};
    struct set seen = {0};
    set_add(&seen, without_slash(own));
    for (size_t i = 0; i < build->source_directories.count; i++) {
        char *directory = without_slash(build->source_directories.item[i]);
        if (set_add(&seen, directory))
            list_add(&last, directory);
    }
    if (set_add(&seen, "."))
        list_add(&last, ".");
    const char *option = "-I";
    bool only_once = false;
    if (build->family == FAMILY_GNU || build->family == FAMILY_CLANG) {
        option = "-idirafter";
        only_once = true;
    } else if (build->family == FAMILY_TINY && last.count && find_system_directories(build)) {
        /* TCC has no such option, but searches these directories in the given order. */
        option = "-isystem";
        for (size_t i = 0; i < build->system_directories.count; i++) {
            list_add(command, option);
            list_add(command, build->system_directories.item[i]);
        }
    }
    for (size_t i = 0; i < last.count; i++) {
        if (only_once && has_a_place(build, last.item[i]))
            continue;
        list_add(command, option);
        list_add(command, last.item[i]);
    }
}

/* #line does not change the names in __BASE_FILE__ and in the data for debuggers. */
static void add_name_map(const struct build *build, struct list *command, const char *from, const char *to)
{
    bool all = build->version >= (build->family == FAMILY_GNU ? 8 : 15);
    if (build->family != FAMILY_GNU && build->family != FAMILY_CLANG)
        return;
    list_add(command, joined(all ? "-ffile-prefix-map=" : "-fdebug-prefix-map=", from, "=", to, NULL));
    if (all && build->family == FAMILY_CLANG)
        list_add(command, "-fno-file-reproducible"); /* otherwise __FILE__ loses a "./" at its start */
}

struct unit {
    const struct item *source;
    struct list command; /* without the options that name output files */
    const char *input;   /* for standard input, or null */
    const char *object;
    size_t number;
};

static void prepare_unit(struct build *build, struct unit *unit)
{
    const struct item *source = unit->source;
    char *own = directory_part(source->text);
    const char *path = source->text;
    bool known_family = build->family == FAMILY_GNU || build->family == FAMILY_CLANG;
    struct list *command = &unit->command;

    list_add_all(command, &build->request->compiler);
    if (needs_copy(build, source)) {
        char *directory = file_in_place(build, formatted("s%zu", unit->number));
        if (mkdir(directory, 0700) != 0)
            fail("cannot create %s: %s", directory, reason(errno));
        path = in_directory(directory, base_name(source->text));
        write_copy(source, path);
        const char *from = joined(directory, "/", NULL), *to = own;
        bool tiny = build->family == FAMILY_TINY;
        if (source->language && (tiny || (build->family == FAMILY_GNU && !*own))) {
            /*
             * From standard input GCC finds and names headers exactly as for a file without a directory. TCC would
             * put the directory of the copy in front of the name in the #line directive.
             */
            unit->input = path;
            path = "-";
            from = "<stdin>";
            to = source->text;
        }
        if (!unit->input || *own) {
            list_add(command, known_family ? "-iquote" : "-I");
            list_add(command, without_slash(own));
        }
        if (!strchr(from, '=') && !strchr(to, '='))
            add_name_map(build, command, from, to);
    }

    for (size_t i = 0; i < build->request->count; i++) {
        const struct item *item = &build->request->item[i];
        if (item->kind != ITEM_OPTION || is_linker_word(build, item))
            continue;
        list_add(command, item->text);
        if (item->value)
            list_add(command, item->value);
    }
    add_last_directories(build, command, own);
    if (source->language) {
        list_add(command, "-x");
        list_add(command, source->language);
    }
    list_add(command, path);
}

static struct list with_output(const struct unit *unit, const char *object)
{
    struct list command = {0};
    list_add_all(&command, &unit->command);
    list_add(&command, "-c");
    list_add(&command, "-o");
    list_add(&command, object);
    return command;
}

static bool compile_unit(struct build *build, struct unit *unit, const char *dependencies)
{
    struct list command = with_output(unit, unit->object);
    if (build->family == FAMILY_GNU || build->family == FAMILY_CLANG) {
        const char *const options[] = {"-MD", "-MF", dependencies, "-MT", "c"};
        for (size_t i = 0; i < sizeof options / sizeof *options; i++)
            list_add(&command, options[i]);
    }
    show_command("compiling", &command);
    struct run run = {.command = &command, .executable = build->request->executable, .input = unit->input,
                      .temporary = build->place->path, .messages = &build->record->messages};
    return run_command(&run);
}

/* ---- what the compiler has read ---- */

static bool in_place(const struct build *build, const char *path)
{
    return starts_with(path, joined(build->place->path, "/", NULL));
}

/* Files of the system are compared by their status only, which also changes with every new version of a package. */
static bool in_system(const char *path)
{
    return starts_with(path, "/usr/") || starts_with(path, "/lib");
}

static void record_input(struct build *build, const char *path)
{
    if (in_place(build, path))
        return;
    if (in_system(path))
        record_status(build->record, path);
    else
        record_file(build->record, path);
}

static void add_user_directory(struct build *build, const char *directory)
{
    /* These characters are changed or not marked when the compiler lists the names of the files it has read. */
    const char *unclear = build->family == FAMILY_CLANG ? "\\\t" : build->family == FAMILY_TINY ? "\n" : "";
    if (strpbrk(directory, unclear))
        record_obstacle(build->record, "the compiler does not write names like %s exactly", directory);
    directory = strcmp(directory, "") == 0 ? "" : without_slash(directory);
    if (set_add(&build->user_set, directory))
        list_add(&build->user_directories, directory);
}

static bool from_user(const struct build *build, const char *path)
{
    if (!in_system(path))
        return true;
    for (size_t i = 0; i < build->user_directories.count; i++) {
        const char *directory = build->user_directories.item[i];
        if (*directory && starts_with(path, in_directory(directory, "")))
            return true;
    }
    return false;
}

static void collect_user_directories(struct build *build)
{
    static const char *const variables[] = {"CPATH", "C_INCLUDE_PATH", "CPLUS_INCLUDE_PATH", "OBJC_INCLUDE_PATH"};
    for (size_t i = 0; i < build->source_directories.count; i++)
        add_user_directory(build, build->source_directories.item[i]);
    for (size_t i = 0; i < build->options; i++) {
        const struct item *option = &build->option[i];
        static const char *const names[] = {"-I", "-iquote", "-isystem", "-idirafter", "--include-directory"};
        for (size_t k = 0; k < sizeof names / sizeof *names; k++)
            if (value_of(option, names[k]))
                add_user_directory(build, value_of(option, names[k]));
        if (strcmp(option->text, "-include") == 0 || strcmp(option->text, "-imacros") == 0)
            add_user_directory(build, "");
    }
    for (size_t i = 0; i < sizeof variables / sizeof *variables; i++) {
        const char *value = getenv(variables[i]), *directory;
        while ((directory = next_directory(&value)))
            add_user_directory(build, directory);
    }
}

/*
 * A header may appear later in a directory that is searched before the one where it was found now. Its name in the
 * source is not known, but it is one of the ends of the path: for /usr/include/sys/types.h these are types.h,
 * sys/types.h, include/sys/types.h and so on. If the first part of such a name does not exist in a directory, all
 * names that begin with it do not exist there either, which keeps the number of facts small.
 */
static void record_places_before(struct build *build, const char *path)
{
    for (const char *name = base_name(path);;) {
        if (*name && *name != '/') {
            size_t part = strcspn(name, "/");
            for (size_t i = 0; i < build->user_directories.count; i++) {
                const char *directory = build->user_directories.item[i];
                char *first = in_directory(directory, keep_bytes(name, part));
                if (!name[part] || !exists(first))
                    record_absence(build->record, first);
                else
                    record_absence(build->record, in_directory(directory, name));
            }
        }
        if (name == path)
            return;
        name--; /* the slash */
        while (name > path && name[-1] != '/')
            name--;
    }
}

/*
 * That a header was removed while the compiler was running can only be seen in its directory, which may also have changed
 * for other reasons. This doubt is not worth a new compilation for what the headers of the system ask for.
 */
static void record_answer(struct build *build, bool ours, const char *path)
{
    if (ours || exists(path))
        record_existence(build->record, path);
    else
        record_absence(build->record, path);
}

/* __has_include and its relatives can say that a file does not exist, which no list of files shows. */
static void record_question(struct build *build, const char *path, const char *text)
{
    const char *word = text;
    bool ours = from_user(build, path);
    text += strspn(text, " \t");
    if (*text != '(')
        return; /* only a test whether the compiler knows the word */
    text++;
    text += strspn(text, " \t");
    char end = *text == '"' ? '"' : *text == '<' ? '>' : 0;
    size_t length = end ? strcspn(text + 1, end == '"' ? "\"\n" : ">\n") : 0;
    if (!length || text[1 + length] != end) {
        /* In headers of the system these are definitions of macros and comments. */
        if (ours)
            record_obstacle(build->record, "%s asks for a header whose name is not written there: %.20s", path, word);
        return;
    }
    char *name = keep_bytes(text + 1, length);
    if (is_absolute(name)) {
        record_answer(build, ours, name);
        return;
    }
    if (!find_system_directories(build)) {
        record_obstacle(build->record, "%s asks for a header, and the compiler does not tell where it looks", path);
        return;
    }
    record_answer(build, ours, in_directory(directory_part(path), name));
    for (size_t i = 0; i < build->user_directories.count; i++)
        record_answer(build, ours, in_directory(build->user_directories.item[i], name));
    for (size_t i = 0; i < build->system_directories.count; i++)
        record_answer(build, ours, in_directory(build->system_directories.item[i], name));
    record_answer(build, ours, name);
}

static bool is_name_character(char character)
{
    return isalnum((unsigned char)character) || character == '_';
}

/* Returns true if the text contains a directive with which an assembler reads another file. */
static bool examine_text(struct build *build, const char *path, const struct buffer *text)
{
    static const char *const questions[] = {"__has_include", "__has_include_next", "__has_embed"};
    bool includes = false;
    const char *next = text->data, *end = text->data + text->size;
    while ((next = memchr(next, '_', (size_t)(end - next)))) {
        for (size_t i = 0; i < sizeof questions / sizeof *questions; i++) {
            size_t length = strlen(questions[i]);
            if ((size_t)(end - next) > length && memcmp(next, questions[i], length) == 0 &&
                !is_name_character(next[length]))
                record_question(build, path, next + length);
        }
        next++;
    }
    static const char *const directives[] = {"incbin", ".include"};
    for (size_t i = 0; i < sizeof directives / sizeof *directives; i++)
        includes |= memmem(text->data, text->size, directives[i], strlen(directives[i])) != NULL;
    return includes;
}

/* Compiles once more to learn which files the assembler reads. */
static void record_assembler_files(struct build *build, const struct unit *unit)
{
    const char *obstacle = joined(unit->source->text, ": it is not known which files the assembler reads", NULL);
    char *list_file = file_in_place(build, formatted("a%zu.d", unit->number));
    struct list command = with_output(unit, file_in_place(build, formatted("a%zu.o", unit->number)));
    for (size_t i = 0; i < command.count; i++)
        if (starts_with(command.item[i], "-flto"))
            record_obstacle(build->record, "%s", obstacle);
    if (build->family == FAMILY_CLANG)
        list_add(&command, "-fno-integrated-as");
    const char *const options[] = {"-Xassembler", "--MD", "-Xassembler", list_file};
    for (size_t i = 0; i < sizeof options / sizeof *options; i++)
        list_add(&command, options[i]);

    struct run run = {.command = &command, .executable = build->request->executable, .input = unit->input,
                      .temporary = build->place->path, .silent = true};
    struct buffer content = {0};
    struct list files = {0};
    if ((build->family != FAMILY_GNU && build->family != FAMILY_CLANG) || !run_command(&run) ||
        !read_file(list_file, TEXT_LIMIT, &content) || !read_make_rule(&content, &files)) {
        record_obstacle(build->record, "%s", obstacle);
        return;
    }
    for (size_t i = 0; i < files.count; i++)
        if (strcmp(files.item[i], "-") != 0 && strcmp(files.item[i], "{standard input}") != 0)
            record_input(build, files.item[i]);
}

/* TCC leaves system headers out of the list that -MD makes, but tells about every file if it is asked to. */
static bool list_files_of_tiny(struct build *build, const struct unit *unit, struct list *files)
{
    struct list command = with_output(unit, file_in_place(build, formatted("t%zu.o", unit->number)));
    struct buffer text = {0};
    list_add(&command, "-vv");
    struct run run = {.command = &command, .executable = build->request->executable, .input = unit->input,
                      .temporary = build->place->path, .output = &text, .silent = true};
    return run_command(&run) && read_arrow_lines(&text, files);
}

static void record_unit(struct build *build, const struct unit *unit, const char *dependencies)
{
    struct list files = {0};
    struct buffer content = {0};
    bool known = false;
    if (build->family == FAMILY_TINY)
        known = list_files_of_tiny(build, unit, &files);
    else if (build->family != FAMILY_OTHER)
        known = read_file(dependencies, TEXT_LIMIT, &content) && read_make_rule(&content, &files);
    if (!known)
        record_obstacle(build->record, "the compiler does not tell which files it has read");

    if (!unit->source->irregular)
        list_add(&files, unit->source->text);
    for (size_t i = 0; i < files.count; i++)
        if (!in_place(build, files.item[i]) && from_user(build, files.item[i]))
            add_user_directory(build, directory_part(files.item[i]));

    bool reads_more = false;
    for (size_t i = 0; i < files.count; i++) {
        const char *path = files.item[i];
        if (in_place(build, path) || strcmp(path, "-") == 0 || (unit->input && strcmp(path, "<stdin>") == 0))
            continue;
        record_input(build, path);
        record_places_before(build, path);
        struct buffer text = {0};
        if (!read_file(path, TEXT_LIMIT, &text))
            record_obstacle(build->record, "cannot read %s: %s", path, reason(errno));
        else if (text.size && examine_text(build, path, &text) && from_user(build, path))
            reads_more = true;
    }
    if (unit->source->irregular && unit->source->content.size)
        reads_more |= examine_text(build, unit->source->text, &unit->source->content);
    if (reads_more)
        record_assembler_files(build, unit);
}

/* Libraries that -l can find in the directories of the user, and files that are named in options. */
static void record_options(struct build *build)
{
    struct list directories = {0};
    const struct request *request = build->request;
    for (size_t i = 0; i < build->options; i++)
        if (value_of(&build->option[i], "-L"))
            list_add(&directories, value_of(&build->option[i], "-L"));
    const char *value = getenv("LIBRARY_PATH");
    while (value && *value) {
        size_t length = strcspn(value, ":");
        list_add(&directories, length ? keep_bytes(value, length) : ".");
        value += length + (value[length] == ':');
    }

    for (size_t i = 0; i < request->count; i++)
        if (request->item[i].kind == ITEM_INPUT)
            record_input(build, request->item[i].text);
    for (size_t i = 0; i < build->options; i++) {
        const struct item *item = &build->option[i];
        const char *name = value_of(item, "-l");
        if (name) {
            const char *const candidates[] = {joined("lib", name, ".so", NULL), joined("lib", name, ".a", NULL),
                                              name[0] == ':' ? name + 1 : NULL};
            for (size_t k = 0; k < directories.count; k++)
                for (size_t n = 0; n < 3 && candidates[n]; n++) {
                    char *path = in_directory(directories.item[k], candidates[n]);
                    if (exists(path))
                        record_file(build->record, path);
                    else
                        record_existence(build->record, path);
                }
        }
        if (starts_with(item->text, "-fprofile-use") || starts_with(item->text, "-fbranch-prob") ||
            starts_with(item->text, "-fauto-profile") || starts_with(item->text, "-fmodules"))
            record_obstacle(build->record, "with %s the compiler reads files that it does not name", item->text);
        /* -specs=FILE, -Wl,-T,FILE, -Wl,@FILE and the like */
        const char *const texts[] = {item->text, item->value};
        for (size_t k = 0; k < 2 && texts[k]; k++)
            for (const char *part = texts[k]; *part;) {
                part += *part == '@';
                size_t length = strcspn(part, "=,");
                char *path = keep_bytes(part, length);
                struct stat status;
                if (length && stat(path, &status) == 0 && S_ISREG(status.st_mode))
                    record_file(build->record, path);
                part += length + (part[length] != '\0');
            }
    }
}

/* ---- linking ---- */

/* GNU ld writes names as they are, LLVM's linker writes them like GCC does. */
static const char *existing_name(const char *name)
{
    struct buffer rule = {0};
    struct list files = {0};
    if (exists(name) || !strpbrk(name, "\\$"))
        return name;
    buffer_text(&rule, joined("c: ", name, "\n", NULL));
    return read_make_rule(&rule, &files) && files.count == 1 ? files.item[0] : name;
}

static bool link_program(struct build *build, const struct unit *units, const char *program)
{
    const struct request *request = build->request;
    struct list command = {0};
    list_add_all(&command, &request->compiler);
    if (build->family == FAMILY_CLANG)
        list_add(&command, "-Wno-unused-command-line-argument"); /* most options are for the step before */
    size_t next = 0;
    for (size_t i = 0; i < request->count; i++) {
        const struct item *item = &request->item[i];
        if (item->kind == ITEM_SOURCE) {
            list_add(&command, units[next++].object);
            continue;
        }
        list_add(&command, item->kind == ITEM_INPUT ? plain_file(item->text) : item->text);
        if (item->value)
            list_add(&command, item->value);
    }
    if (request->add_cxx_library)
        list_add(&command, "-lstdc++");
    list_add(&command, "-o");
    list_add(&command, program);
    show_command("linking", &command);

    /*
     * The linker is asked for a list of the files it reads. Not all linkers know this option. If it does not work, or
     * if there is anything to say, the command runs once more as the user would have written it.
     */
    if (build->family == FAMILY_GNU || build->family == FAMILY_CLANG) {
        struct list asking = {0};
        struct buffer messages = {0}, content = {0};
        struct list files = {0};
        char *list_file = file_in_place(build, "link.d");
        list_add_all(&asking, &command);
        list_add(&asking, "-Xlinker");
        list_add(&asking, joined("--dependency-file=", list_file, NULL));
        bool good = run_quietly(build, &asking, NULL, &messages);
        if (good && read_file(list_file, TEXT_LIMIT, &content) && read_linker_rule(&content, &files))
            for (size_t i = 0; i < files.count; i++)
                record_input(build, existing_name(files.item[i]));
        if (good && !messages.size)
            return true;
        unlink(program);
    }
    struct run run = {.command = &command, .executable = request->executable, .temporary = build->place->path,
                      .messages = &build->record->messages};
    return run_command(&run);
}

/* ---- all together ---- */

char *build_program(const struct request *request, const struct place *place, struct record *record)
{
    struct build build = {.request = request, .place = place, .record = record};
    *record = (struct record){.start = place->start};
    char *directory = file_in_place(&build, "bin");
    if (mkdir(directory, 0700) != 0)
        fail("cannot create %s: %s", directory, reason(errno));
    char *program = in_directory(directory, base_name(request->name));

    find_family(&build);
    collect_options(&build);
    for (size_t i = 0; i < build.options; i++) {
        const char *text = build.option[i].text;
        /* Clang's programs write such data to the current directory. */
        if (classify_option(text).use == USE_LOST || (build.family == FAMILY_GNU && starts_with(text, "-fprofile-generate")))
            fail("the option %s is not possible here, its files would be lost", text);
        const char *value = build.option[i].value ? build.option[i].value : text + classify_option(text).value_at;
        if (*value != '-')
            remember_way(record, value);
    }
    for (size_t i = 0; i < request->tools.count; i++)
        remember_way(record, request->tools.item[i]);
    struct unit *units = keep((request->sources + 1) * sizeof *units);
    size_t count = 0;
    for (size_t i = 0; i < request->count; i++) {
        const struct item *item = &request->item[i];
        if (item->kind != ITEM_SOURCE)
            continue;
        units[count] = (struct unit){.source = item, .number = count};
        remember_way(record, item->text);
        list_add(&build.source_directories, directory_part(item->text));
        char *objects = file_in_place(&build, formatted("o%zu", count));
        if (mkdir(objects, 0700) != 0)
            fail("cannot create %s: %s", objects, reason(errno));
        units[count++].object = joined(objects, "/", base_name(item->text), ".o", NULL);
    }

    /* All sources are compiled even if one has an error, so that all messages are seen at once. */
    bool good = true;
    for (size_t i = 0; i < count; i++) {
        prepare_unit(&build, &units[i]);
        good &= compile_unit(&build, &units[i], file_in_place(&build, formatted("m%zu.d", i)));
    }
    if (!good || !link_program(&build, units, program)) {
        if (has_little_space(place->path))
            say("there is almost no space left in %s", place->path);
        return NULL;
    }
    struct stat status;
    if (stat(program, &status) != 0 || !S_ISREG(status.st_mode))
        fail("the compiler reported no error, but there is no program");

    collect_user_directories(&build);
    for (size_t i = 0; i < count && !record->obstacle; i++)
        record_unit(&build, &units[i], file_in_place(&build, formatted("m%zu.d", i)));
    if (!record->obstacle) {
        record_options(&build);
        record_helpers(&build);
    }
    for (size_t i = 0; i < request->tools.count; i++)
        record_status(record, request->tools.item[i]);
    if (!digest_file(program, record->digest, &status))
        fail("cannot read %s: %s", program, reason(errno));
    record->size = (size_t)status.st_size;
    return program;
}

/* The data for a debugger name the current directory. */
static bool is_for_debugger(const char *option)
{
    return starts_with(option, "-g");
}

void request_key(const struct request *request, char key[41])
{
    static const char *const variables[] = {
        "CPATH", "C_INCLUDE_PATH", "CPLUS_INCLUDE_PATH", "OBJC_INCLUDE_PATH", "OBJCPLUS_INCLUDE_PATH", "LIBRARY_PATH",
        "COMPILER_PATH", "GCC_EXEC_PREFIX", "LD_RUN_PATH", "LDEMULATION", "GNUTARGET", "SOURCE_DATE_EPOCH",
        "CCC_OVERRIDE_OPTIONS", "MACOSX_DEPLOYMENT_TARGET", "SDKROOT"};
    struct digest digest;
    char text[DIGEST_TEXT];
    digest_start(&digest);
    digest_field(&digest, "c-request 1");

    /* The program contains the names of its sources, so different ways to write a name give different programs. */
    bool relative = !is_absolute(request->name), debugging = false;
    digest_field(&digest, request->name);
    digest_field(&digest, request->cxx ? "c++" : "c");
    digest_field(&digest, request->add_cxx_library ? "library" : "");
    for (size_t i = 0; i < request->compiler.count; i++) {
        digest_field(&digest, request->compiler.item[i]);
        debugging |= is_for_debugger(request->compiler.item[i]);
    }
    for (size_t i = 0; i < request->tools.count; i++) {
        struct stat status;
        digest_field(&digest, request->tools.item[i]);
        if (stat(request->tools.item[i], &status) == 0) {
            struct timespec changed_at = change_time(&status);
            digest_field(&digest, formatted("%ju %ju %jd %ld", (uintmax_t)status.st_ino, (uintmax_t)status.st_size,
                                            (intmax_t)changed_at.tv_sec, changed_at.tv_nsec));
        }
    }
    digest_field(&digest, "items");
    for (size_t i = 0; i < request->count; i++) {
        const struct item *item = &request->item[i];
        digest_field(&digest, formatted("%d %d", (int)item->kind, item->value != NULL));
        digest_field(&digest, item->text);
        digest_field(&digest, item->value ? item->value : "");
        digest_field(&digest, item->language ? item->language : "");
        if (item->irregular) {
            digest_field(&digest, formatted("%zu", item->content.size));
            digest_add(&digest, item->content.data ? item->content.data : "", item->content.size);
        }
        if (item->kind == ITEM_OPTION)
            debugging |= is_for_debugger(item->text);
        else
            relative |= !is_absolute(item->text);
    }
    for (size_t i = 0; i < sizeof variables / sizeof *variables; i++) {
        const char *value = getenv(variables[i]);
        digest_field(&digest, value ? joined("=", value, NULL) : "");
    }
    /*
     * The directory matters for relative names. It does not for a script with an absolute path: this one shall not be
     * compiled again in every directory where it is used. Relative names in its record are looked up where it runs.
     */
    if (relative || debugging) {
        char *directory = getcwd(NULL, 0);
        digest_field(&digest, directory ? directory : "?");
        free(directory);
    }
    digest_end(&digest, text);
    memcpy(key, text, 40);
    key[40] = '\0';
}
