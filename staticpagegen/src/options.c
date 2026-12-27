#include "platform.h"

#include "options.h"
#include "text.h"

#include <string.h>

static const char usage[] =
    "Usage: " PROGRAM_NAME " [options] directory\n"
    "\n"
    "Publishes a directory tree as static pages. Every directory gets a page with links to what is in it, and\n"
    "the files are copied next to the pages.\n"
    "\n"
    "What to make (both, if neither is given):\n"
    "  -h                      web pages, in the directory xhtml\n"
    "  -g                      Gopher menus, in the directory gopher\n"
    "\n"
    "Where and how:\n"
    "  -o, --output DIR        place xhtml and gopher in DIR (default: the working directory)\n"
    "  -T TEXT                 title and heading of the pages (default: Page)\n"
    "  -U HOST                 host name in Gopher links (default: server)\n"
    "  --gopher-port N         port in Gopher links, 1 to 65535 (default: the word port)\n"
    "  -H NAME                 web page standard: xhtml_basic_1-0\n"
    "  -G NAME                 Gopher server: geomyidae\n"
    "  --html-template FILE    template for web pages\n"
    "  --gopher-template FILE  template for Gopher menus\n"
    "\n"
    "What to publish:\n"
    "  -a, --all               also names that start with a dot\n"
    "  -P                      ignore symbolic links\n"
    "  --allow-outside-links   follow symbolic links that lead out of the directory\n"
    "\n"
    "Other:\n"
    "  --force                 write all files again, even if they are up to date\n"
    "  -v                      say what is done; -vv also says what is not done\n"
    "  --print-template KIND   print the built-in template, html or gopher\n"
    "  -V                      print the version\n"
    "  --help                  print this text\n"
    "\n"
    "Exit codes: 0 everything is up to date, 1 something could not be published, 2 wrong command line.\n";

enum option {
    OPT_WEB, OPT_GOPHER, OPT_OUTPUT, OPT_TITLE, OPT_HOST, OPT_PORT, OPT_STANDARD, OPT_SERVER, OPT_WEB_TEMPLATE,
    OPT_GOPHER_TEMPLATE, OPT_ALL, OPT_IGNORE_LINKS, OPT_OUTSIDE, OPT_FORCE, OPT_VERBOSE, OPT_PRINT_TEMPLATE,
    OPT_VERSION, OPT_HELP
};

static const struct {
    enum option option;
    char letter; /* '\0' if there is no short form */
    const char *word; /* NULL if there is no long form */
    bool has_value;
} known[] = {
    {OPT_WEB, 'h', NULL, false},
    {OPT_GOPHER, 'g', NULL, false},
    {OPT_OUTPUT, 'o', "output", true},
    {OPT_TITLE, 'T', NULL, true},
    {OPT_HOST, 'U', NULL, true},
    {OPT_PORT, '\0', "gopher-port", true},
    {OPT_STANDARD, 'H', NULL, true},
    {OPT_SERVER, 'G', NULL, true},
    {OPT_WEB_TEMPLATE, '\0', "html-template", true},
    {OPT_GOPHER_TEMPLATE, '\0', "gopher-template", true},
    {OPT_ALL, 'a', "all", false},
    {OPT_IGNORE_LINKS, 'P', NULL, false},
    {OPT_OUTSIDE, '\0', "allow-outside-links", false},
    {OPT_FORCE, '\0', "force", false},
    {OPT_VERBOSE, 'v', NULL, false},
    {OPT_PRINT_TEMPLATE, '\0', "print-template", true},
    {OPT_VERSION, 'V', NULL, false},
    {OPT_HELP, '\0', "help", false},
};

/* Stops with a message made of a quoted piece of the command line between two texts. */
static void reject(struct options *o, const char *before, const char *piece, size_t length, const char *after)
{
    o->action = ACTION_REJECT;
    buf_clear(&o->text);
    buf_str(&o->text, before);
    if (piece != NULL) {
        buf_byte(&o->text, '"');
        text_add_visible(&o->text, piece, length);
        buf_byte(&o->text, '"');
    }
    buf_str(&o->text, after);
}

static void print(struct options *o, const char *text)
{
    o->action = ACTION_PRINT;
    buf_str(&o->text, text);
}

static bool is_host(const char *text)
{
    static const char allowed[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789.-_:%";

    return *text != '\0' && text[strspn(text, allowed)] == '\0';
}

static bool read_port(struct options *o, const char *text)
{
    unsigned long value = 0;
    struct buf digits = {0};

    if (*text == '\0')
        return false;
    for (; *text != '\0'; text++) {
        if (*text < '0' || *text > '9')
            return false;
        value = value * 10 + (unsigned long)(*text - '0');
        if (value > 65535)
            return false;
    }
    if (value == 0)
        return false;
    buf_unum(&digits, value);
    memcpy(o->port, digits.data, digits.len + 1);
    buf_free(&digits);
    o->settings.port = o->port;
    return true;
}

/* `value` is empty if the option takes none. Returns false if the rest of the command line does not matter any more. */
static bool apply(struct options *o, enum option option, const char *value)
{
    struct settings *s = &o->settings;
    const size_t length = strlen(value);

    switch (option) {
    case OPT_WEB:
        s->make[KIND_WEB] = true;
        break;
    case OPT_GOPHER:
        s->make[KIND_GOPHER] = true;
        break;
    case OPT_OUTPUT:
        if (length == 0) {
            reject(o, "the name of the output directory is empty", NULL, 0, "");
            return false;
        }
        s->output = value;
        break;
    case OPT_TITLE:
        if (text_has_control(value)) {
            reject(o, "the title ", value, length, " contains a control character");
            return false;
        }
        s->title = value;
        break;
    case OPT_HOST:
        if (!is_host(value)) {
            reject(o, "", value, length, " is not a host name or address; -U takes letters, digits and . - _ : %");
            return false;
        }
        s->host = value;
        break;
    case OPT_PORT:
        if (!read_port(o, value)) {
            reject(o, "", value, length, " is not a port; --gopher-port takes a number from 1 to 65535");
            return false;
        }
        break;
    case OPT_STANDARD:
        if (strcmp(value, "xhtml_basic_1-0") != 0) {
            reject(o, "", value, length, " is not a known page standard; -H takes xhtml_basic_1-0");
            return false;
        }
        break;
    case OPT_SERVER:
        if (strcmp(value, "geomyidae") != 0) {
            reject(o, "", value, length, " is not a known Gopher server; -G takes geomyidae");
            return false;
        }
        break;
    case OPT_WEB_TEMPLATE:
    case OPT_GOPHER_TEMPLATE:
        if (length == 0) {
            reject(o, "the name of the template file is empty", NULL, 0, "");
            return false;
        }
        s->template_file[option == OPT_WEB_TEMPLATE ? KIND_WEB : KIND_GOPHER] = value;
        break;
    case OPT_ALL:
        s->all_names = true;
        break;
    case OPT_IGNORE_LINKS:
        s->ignore_links = true;
        break;
    case OPT_OUTSIDE:
        s->allow_outside = true;
        break;
    case OPT_FORCE:
        s->force = true;
        break;
    case OPT_VERBOSE:
        if (s->verbosity < 2)
            s->verbosity++;
        break;
    case OPT_PRINT_TEMPLATE:
        if (strcmp(value, "html") == 0)
            print(o, template_builtin(KIND_WEB));
        else if (strcmp(value, "gopher") == 0)
            print(o, template_builtin(KIND_GOPHER));
        else
            reject(o, "", value, length, " is not a kind of template; --print-template takes html or gopher");
        return false;
    case OPT_VERSION:
        print(o, PROGRAM_NAME " " PROGRAM_VERSION "\n");
        return false;
    case OPT_HELP:
        print(o, usage);
        return false;
    }
    return true;
}

/* Handles "--word", "--word=value" and "--word value". */
static bool read_word(struct options *o, const char *argument, const char *next, bool *used_next)
{
    const char *word = argument + 2;
    const char *equals = strchr(word, '=');
    const size_t length = equals != NULL ? (size_t)(equals - word) : strlen(word);
    size_t i;

    for (i = 0; i < sizeof known / sizeof known[0]; i++) {
        if (known[i].word == NULL || strlen(known[i].word) != length || memcmp(known[i].word, word, length) != 0)
            continue;
        if (!known[i].has_value) {
            if (equals == NULL)
                return apply(o, known[i].option, "");
            reject(o, "the option ", argument, length + 2, " takes no value");
            return false;
        }
        if (equals != NULL)
            return apply(o, known[i].option, equals + 1);
        if (next == NULL) {
            reject(o, "the option ", argument, length + 2, " needs a value");
            return false;
        }
        *used_next = true;
        return apply(o, known[i].option, next);
    }
    reject(o, "unknown option ", argument, length + 2, "");
    return false;
}

/* Handles "-a", "-ab", "-avalue" and "-a value". */
static bool read_letters(struct options *o, const char *argument, const char *next, bool *used_next)
{
    const char *at;

    for (at = argument + 1; *at != '\0'; at++) {
        char shown[2];
        size_t i;

        for (i = 0; i < sizeof known / sizeof known[0]; i++)
            if (known[i].letter == *at)
                break;
        shown[0] = '-';
        shown[1] = *at;
        if (i == sizeof known / sizeof known[0]) {
            reject(o, "unknown option ", shown, sizeof shown, "");
            return false;
        }
        if (known[i].has_value) {
            if (at[1] != '\0')
                return apply(o, known[i].option, at + 1);
            if (next == NULL) {
                reject(o, "the option ", shown, sizeof shown, " needs a value");
                return false;
            }
            *used_next = true;
            return apply(o, known[i].option, next);
        }
        if (!apply(o, known[i].option, ""))
            return false;
    }
    return true;
}

void options_read(struct options *o, int count, char *const *arguments)
{
    bool only_names = false;
    int i;

    memset(o, 0, sizeof *o);
    o->settings.title = "Page";
    o->settings.host = "server";
    o->settings.port = "port";
    for (i = 1; i < count; i++) {
        const char *argument = arguments[i];
        const char *next = i + 1 < count ? arguments[i + 1] : NULL;
        bool used_next = false;

        if (only_names || argument[0] != '-' || argument[1] == '\0') {
            if (argument[0] == '\0') {
                reject(o, "the name of the source directory is empty", NULL, 0, "");
                return;
            }
            if (o->settings.source != NULL) {
                reject(o, "only one source directory can be given, but ", argument, strlen(argument), " is another one");
                return;
            }
            o->settings.source = argument;
        } else if (strcmp(argument, "--") == 0) {
            only_names = true;
        } else if (argument[1] == '-') {
            if (!read_word(o, argument, next, &used_next))
                return;
        } else if (!read_letters(o, argument, next, &used_next)) {
            return;
        }
        if (used_next)
            i++;
    }
    if (o->settings.source == NULL) {
        reject(o, "the source directory is missing", NULL, 0, "");
        return;
    }
    if (!o->settings.make[KIND_WEB] && !o->settings.make[KIND_GOPHER]) {
        o->settings.make[KIND_WEB] = true;
        o->settings.make[KIND_GOPHER] = true;
    }
}

void options_free(struct options *o)
{
    buf_free(&o->text);
}
