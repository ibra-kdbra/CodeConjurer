#include "request.h"
#include "options.h"
#include "words.h"

#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

enum {
    LINE_LIMIT = 1 << 16,          /* longest first line that is looked at */
    LIST_LIMIT = 1 << 20,          /* largest file with options (@FILE) */
    IRREGULAR_LIMIT = 64 << 20     /* largest source from a pipe */
};

static const char blanks[] = " \t";

/* ---- the first line of a script ---- */

static const char *skip_blanks(const char *text)
{
    return text + strspn(text, blanks);
}

static const char *skip_word(const char *text)
{
    return text + strcspn(text, blanks);
}

/* "env" stands in front of the command: -S and settings of variables come first, then the command itself. */
static const char *skip_env(const char *text)
{
    for (;;) {
        text = skip_blanks(text);
        if (starts_with(text, "-S") && text[2] && !strchr(blanks, text[2])) {
            text += 2;
            continue;
        }
        const char *end = skip_word(text);
        if (*text != '-' && !memchr(text, '=', (size_t)(end - text)))
            return end;
        if (!*text)
            return text;
        text = end;
    }
}

char *interpreter_words(const char *path)
{
    struct stat status;
    if (stat(path, &status) != 0 || !S_ISREG(status.st_mode))
        return NULL;
    int descriptor = open(path, O_RDONLY | O_CLOEXEC);
    if (descriptor < 0)
        return NULL;
    char *line = keep(LINE_LIMIT + 1);
    size_t size = 0;
    ssize_t got;
    while (size < LINE_LIMIT && (got = read(descriptor, line + size, LINE_LIMIT - size)) > 0) {
        size += (size_t)got;
        if (memchr(line, '\n', size))
            break;
    }
    close(descriptor);
    line[strcspn(line, "\r\n")] = '\0';
    if (!starts_with(line, "#!"))
        return NULL;

    const char *interpreter = skip_blanks(line + 2);
    const char *rest = skip_word(interpreter);
    const char *name = base_name(keep_bytes(interpreter, (size_t)(rest - interpreter)));
    if (strcmp(name, "env") == 0)
        rest = skip_env(rest);
    rest = skip_blanks(rest);
    size_t length = strlen(rest);
    while (length && strchr(blanks, rest[length - 1]))
        length--;
    return keep_bytes(rest, length);
}

/* Do these words of the command line come from this line? Either split at blanks only, or by the rules of quoting. */
static bool same_words(const char *line, char **words, size_t count)
{
    struct words quoted = {0};
    if (!split_words(line, false, &quoted) && quoted.count == count) {
        size_t same = 0;
        while (same < count && strcmp(quoted.item[same].text, words[same]) == 0)
            same++;
        if (same == count)
            return true;
    }
    for (size_t i = 0; i < count; i++) {
        line = skip_blanks(line);
        size_t length = strcspn(line, blanks);
        if (strlen(words[i]) != length || memcmp(line, words[i], length) != 0)
            return false;
        line += length;
    }
    return !*skip_blanks(line);
}

static bool is_separator(const char *word)
{
    return strcmp(word, "--") == 0 || strcmp(word, "--\r") == 0;
}

/*
 * A line with several words arrives in one piece on Linux and in separate pieces elsewhere, or if "env -S" is used.
 * Finds the script in the second case: the first file behind "--" whose own first line consists of the words before.
 */
static int find_separate_script(char **words, int count)
{
    for (int i = 0; i + 1 < count; i++) {
        if (!is_separator(words[i]))
            continue;
        char *line = interpreter_words(words[i + 1]);
        return line && same_words(line, words, (size_t)i + 1) ? i + 1 : 0;
    }
    return 0;
}

/* The mistake of a first line whose words do not end with "--". */
static void check_missing_separator(char **words, int count)
{
    if (count < 2 || !*words[0])
        return;
    const char *line = interpreter_words(words[1]);
    if (!line || !*line)
        return;
    size_t length = strlen(words[0]);
    if (strcmp(line, words[0]) == 0) {
        size_t end = strlen(line);
        if (end < 2 || strcmp(line + end - 2, "--") != 0)
            fail("%s: '--' is missing at the end of the first line: #!... %s --", words[1], line);
    } else if (length > 100 && strncmp(line, words[0], length) == 0) {
        fail("%s: the first line is too long, the system passes on only its first %zu characters", words[1], length);
    }
}

/* ---- building the list ---- */

/* Where relative names in the first line of a script are looked for. Null if the words come from elsewhere. */
static const char *script_directory;

static struct item *add_item(struct request *request, enum item_kind kind, const char *text)
{
    if (request->count == request->room) {
        size_t room = request->room ? request->room * 2 : 16;
        struct item *larger = keep(room * sizeof *larger);
        if (request->count)
            memcpy(larger, request->item, request->count * sizeof *larger);
        request->item = larger;
        request->room = room;
    }
    struct item *item = &request->item[request->count++];
    *item = (struct item){.kind = kind, .text = text};
    return item;
}

static const char *from_script(const char *name)
{
    if (!script_directory || !*script_directory || !*name || is_absolute(name))
        return name;
    char *near = in_directory(script_directory, name);
    return exists(near) ? near : name;
}

static char *directory_of_script(const char *script)
{
    struct stat status;
    if (lstat(script, &status) == 0 && S_ISLNK(status.st_mode)) {
        char *real = realpath(script, NULL);
        if (real) {
            char *directory = directory_part(real);
            free(real);
            return directory;
        }
    }
    return directory_part(script);
}

static void replace_patterns(struct words *words, const char *origin)
{
    struct words result = {0};
    for (size_t i = 0; i < words->count; i++) {
        struct word *word = &words->item[i];
        if (!word->pattern) {
            words_add(&result, word->text, NULL);
            continue;
        }
        struct list found = {0};
        if (script_directory && *script_directory && !is_absolute(word->text))
            matching_files(script_directory, word->pattern, &found);
        if (!found.count)
            matching_files("", word->pattern, &found);
        if (!found.count)
            fail("%s%sno file matches the pattern %s", origin ? origin : "", origin ? ": " : "", word->text);
        for (size_t k = 0; k < found.count; k++) {
            /* A file name must not turn into an option. */
            words_add(&result, found.item[k][0] == '-' ? joined("./", found.item[k], NULL) : found.item[k], NULL);
        }
    }
    *words = result;
}

/* Compilers read more words from FILE where @FILE stands. Done here, so that these words are treated like all others. */
static void replace_option_files(struct words *words, int depth)
{
    struct words result = {0};
    bool changed = false;
    for (size_t i = 0; i < words->count; i++) {
        const char *text = words->item[i].text;
        if (text[0] != '@' || !text[1] || exists(text)) {
            words_add(&result, text, NULL);
            continue;
        }
        const char *path = from_script(text + 1);
        struct buffer content = {0};
        if (depth > 10)
            fail("%s: files with options contain each other", text + 1);
        if (!read_file(path, LIST_LIMIT, &content))
            fail("cannot read the options in %s: %s", text + 1, reason(errno));
        struct words more = {0};
        const char *wrong = split_words(content.data ? content.data : "", true, &more);
        if (wrong)
            fail("%s: %s", text + 1, wrong);
        replace_option_files(&more, depth + 1);
        for (size_t k = 0; k < more.count; k++)
            words_add(&result, more.item[k].text, NULL);
        changed = true;
    }
    if (changed)
        *words = result;
}

struct language_state {
    const char *language; /* from -x, null if none is in force */
    const char *first;    /* the language in force before the first file */
    bool file_seen;
};

static void add_options(struct request *request, struct words *words, const char *origin, struct language_state *state)
{
    const char *front = origin ? origin : "";
    const char *colon = origin ? ": " : "";
    for (size_t i = 0; i < words->count; i++) {
        const char *text = words->item[i].text;
        if (text[0] != '-') {
            if (origin)
                fail("%s: '%s' is not an option", origin, text);
            if (!*text)
                fail("there is an empty word among the source files");
            add_item(request, ITEM_INPUT, text)->language = state->language;
            state->file_seen = true;
            continue;
        }
        if (is_separator(text))
            fail("%s%s'--' must be the last word", front, colon);
        if (!text[1])
            fail("%s%sreading a source from standard input is not possible, it belongs to the program", front, colon);

        struct option option = classify_option(text);
        if (option.use == USE_REFUSED)
            fail("%s%sthe option %s is not possible here, there would be no program to run", front, colon, text);
        if (option.use == USE_LOST)
            fail("%s%sthe option %s is not possible here, its files would be lost", front, colon, text);
        const char *value = option.value_at ? text + option.value_at : NULL;
        if (option.separate) {
            if (i + 1 == words->count)
                fail("%s%ssomething is missing behind the option %s", front, colon, text);
            value = words->item[++i].text;
        }
        if (option.use == USE_LANGUAGE) {
            state->language = strcmp(value, "none") == 0 ? NULL : value;
            if (!state->file_seen)
                state->first = state->language;
            continue;
        }
        if (option.searches && value) {
            value = from_script(value);
            if (option.value_at)
                text = joined(keep_bytes(text, option.value_at), value, NULL);
        }
        struct item *item = add_item(request, ITEM_OPTION, text);
        item->value = option.separate ? value : NULL;
        item->link_only = option.use == USE_LINK;
    }
}

/* Decides for every file what it is, and looks at it. */
static void examine_file(struct request *request, struct item *item, bool main_file, bool only_file)
{
    const char *name = item->text;
    struct stat status;
    if (stat(name, &status) != 0) {
        if (errno == ENOENT)
            fail("no such file: %s", name);
        fail("cannot read %s: %s", name, reason(errno));
    }
    if (S_ISDIR(status.st_mode))
        fail("%s is a directory", name);

    enum file_kind kind = classify_file(name);
    if (item->language) {
        item->kind = ITEM_SOURCE;
        item->language_stated = true;
        request->cxx |= language_is_cxx(item->language);
    } else {
        if (kind == FILE_UNKNOWN && (main_file || only_file))
            kind = FILE_C;
        if (kind == FILE_HEADER)
            fail("%s is a header, it cannot be compiled to a program", name);
        item->kind = kind == FILE_LINK || kind == FILE_UNKNOWN ? ITEM_INPUT : ITEM_SOURCE;
        request->cxx |= kind == FILE_CXX || kind == FILE_OTHER_CXX;
        if (kind == FILE_C)
            item->language = "c";
        else if (kind == FILE_CXX)
            item->language = "c++";
    }

    int descriptor = open(name, O_RDONLY | O_CLOEXEC);
    if (descriptor < 0)
        fail("cannot read %s: %s", name, reason(errno));
    bool changing_name = starts_with(name, "/dev/") || starts_with(name, "/proc/");
    if (S_ISREG(status.st_mode) && !changing_name) {
        unsigned char start[5];
        ssize_t got = read(descriptor, start, sizeof start);
        size_t mark = got >= 3 && memcmp(start, "\xef\xbb\xbf", 3) == 0 ? 3 : 0;
        item->has_mark = mark > 0;
        item->has_first_line = got >= (ssize_t)mark + 2 && start[mark] == '#' && start[mark + 1] == '!';
        if (got < 0)
            fail("cannot read %s: %s", name, reason(errno));
    } else if (item->kind == ITEM_SOURCE) {
        item->irregular = true;
        if (!read_descriptor(descriptor, IRREGULAR_LIMIT, &item->content))
            fail("cannot read %s: %s", name, reason(errno));
    }
    close(descriptor);
    if (item->kind == ITEM_SOURCE)
        request->sources++;
}

/* ---- the compiler ---- */

static bool is_program(const char *path)
{
    struct stat status;
    return stat(path, &status) == 0 && S_ISREG(status.st_mode) && access(path, X_OK) == 0;
}

char *find_program(const char *command)
{
    if (!*command)
        return NULL;
    if (strchr(command, '/'))
        return is_program(command) ? keep_text(command) : NULL;
    const char *path = getenv("PATH");
    if (!path)
        path = "/usr/local/bin:/usr/bin:/bin";
    for (;;) {
        size_t length = strcspn(path, ":");
        char *directory = length ? keep_bytes(path, length) : ".";
        char *candidate = in_directory(directory, command);
        if (is_program(candidate))
            return candidate;
        if (!path[length])
            return NULL;
        path += length + 1;
    }
}

static const char *setting(const char *name)
{
    const char *value = getenv(name);
    return value && value[strspn(value, " \t")] ? value : NULL;
}

/* False only if the variable is not set and the usual command does not exist. */
static bool choose_compiler(struct request *request, const char *variable, const char *usual)
{
    const char *value = setting(variable);
    struct words words = {0};
    const char *wrong = split_words(value ? value : usual, false, &words);
    if (wrong)
        fail("%s: %s", variable, wrong);
    request->executable = find_program(words.item[0].text);
    if (!request->executable) {
        if (value)
            fail("compiler not found, from the variable %s: %s", variable, value);
        return false;
    }
    list_add(&request->tools, request->executable);
    for (size_t i = 0; i < words.count; i++) {
        list_add(&request->compiler, words.item[i].text);
        /* "ccache gcc": the compiler proper is the second word. */
        char *program = i && words.item[i].text[0] != '-' ? find_program(words.item[i].text) : NULL;
        if (program)
            list_add(&request->tools, program);
    }
    return true;
}

static void find_compiler(struct request *request)
{
    static const char advice[] = "(on Debian and Ubuntu it is in the package build-essential)";
    if (!request->cxx) {
        if (!choose_compiler(request, "CC", "cc"))
            fail("no C compiler found: there is no command 'cc' and the variable CC is not set %s", advice);
        return;
    }
    if (choose_compiler(request, "CXX", "c++"))
        return;
    if (!choose_compiler(request, "CC", "cc"))
        fail("no C++ compiler found: there is no command 'c++' and the variable CXX is not set %s", advice);
    request->add_cxx_library = true;
}

/* ---- all together ---- */

static void add_variable(struct request *request, const char *name, struct language_state *state)
{
    const char *value = setting(name);
    if (!value)
        return;
    struct words words = {0};
    const char *wrong = split_words(value, true, &words);
    if (wrong)
        fail("%s: %s", name, wrong);
    replace_patterns(&words, name);
    replace_option_files(&words, 0);
    add_options(request, &words, name, state);
}

void read_request(struct request *request, char **words, int count)
{
    struct words parts = {0};
    const char *script = NULL; /* the file behind "--" */
    const char *first = words[0];
    const char *text = NULL;
    struct stat status;

    *request = (struct request){0};
    int separate = find_separate_script(words, count);
    if (separate) {
        script = words[separate];
        text = interpreter_words(script);
        script_directory = directory_of_script(script);
        request->arguments = words + separate + 1;
    } else if (*first && stat(first, &status) == 0) {
        if (S_ISDIR(status.st_mode))
            fail("%s is a directory", first);
        check_missing_separator(words, count);
        request->arguments = words + 1;
        request->name = first;
    } else {
        text = first;
        request->arguments = words + 1;
    }

    if (text) {
        const char *wrong = split_words(text, false, &parts);
        if (wrong)
            fail("%s in: %s", wrong, text);
        if (!script && parts.count && is_separator(parts.item[parts.count - 1].text)) {
            if (count < 2)
                fail("no source file behind '--'");
            script = words[1];
            request->arguments = words + 2;
            /* Only words that come from the script itself are looked up near the script. */
            const char *line = interpreter_words(script);
            size_t length = strlen(text);
            while (length && strchr(" \t\r", text[length - 1]))
                length--;
            if (line && strcmp(line, keep_bytes(text, length)) == 0)
                script_directory = directory_of_script(script);
        }
        if (script)
            parts.count--; /* the "--" itself */
        else
            check_missing_separator(words, count);
        if (!script && parts.count == 1 && starts_with(parts.item[0].text, "--"))
            fail("unknown option %s, see c --help", parts.item[0].text);
        replace_patterns(&parts, NULL);
        replace_option_files(&parts, 0);
    }

    /* The files decide about the language, the language about the variables, and these come before the words. */
    struct request files = {0};
    struct language_state state = {0};
    const char *main_name = script ? script : request->name;
    if (main_name)
        add_item(&files, ITEM_INPUT, main_name);
    add_options(&files, &parts, NULL, &state);
    if (script)
        files.item[0].language = state.first;
    size_t file_count = 0;
    for (size_t i = 0; i < files.count; i++)
        file_count += files.item[i].kind != ITEM_OPTION;
    if (!file_count)
        fail("no source file given");
    for (size_t i = 0; i < files.count; i++) {
        struct item *item = &files.item[i];
        if (item->kind == ITEM_OPTION)
            continue;
        bool main_file = main_name && i == 0;
        if (!main_file)
            item->text = from_script(item->text);
        examine_file(&files, item, main_file, file_count == 1);
    }

    struct language_state from_variables = {0};
    add_item(request, ITEM_OPTION, "-O2");
    add_variable(request, "CPPFLAGS", &from_variables);
    add_variable(request, files.cxx ? "CXXFLAGS" : "CFLAGS", &from_variables);
    for (size_t i = 0; i < files.count; i++) {
        struct item *item = add_item(request, files.item[i].kind, NULL);
        *item = files.item[i];
        if (item->kind != ITEM_SOURCE || item->language_stated)
            continue;
        if (from_variables.language)
            item->language = from_variables.language;
        else if (files.cxx && item->language)
            item->language = "c++"; /* a C++ compiler treats all files with a C name as C++, too */
    }
    request->cxx = files.cxx;
    request->sources = files.sources;

    request->name = main_name;
    for (size_t i = 0; !request->name && i < files.count; i++)
        if (files.item[i].kind == ITEM_SOURCE)
            request->name = files.item[i].text;
    for (size_t i = 0; !request->name && i < files.count; i++)
        if (files.item[i].kind == ITEM_INPUT)
            request->name = files.item[i].text;

    find_compiler(request);
}
