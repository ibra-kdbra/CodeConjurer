#include "options.h"

#include <ctype.h>
#include <string.h>

struct known {
    const char *name;
    enum option_use use;
    char form;     /* '=': exactly this word. '+': the value is the next word. '*': the value follows directly or is
                      the next word. '.': anything may follow in the same word. */
    bool searches;
};

/* The first line that fits decides. */
static const struct known table[] = {
    /* No program would come out of these. */
    {"-c", USE_REFUSED, '=', false},
    {"-S", USE_REFUSED, '=', false},
    {"-E", USE_REFUSED, '=', false},
    {"-M", USE_REFUSED, '=', false},
    {"-MM", USE_REFUSED, '=', false},
    {"-MD", USE_REFUSED, '=', false},
    {"-MMD", USE_REFUSED, '=', false},
    {"-MG", USE_REFUSED, '=', false},
    {"-MP", USE_REFUSED, '=', false},
    {"-MF", USE_REFUSED, '*', false},
    {"-MT", USE_REFUSED, '*', false},
    {"-MQ", USE_REFUSED, '*', false},
    {"-MJ", USE_REFUSED, '*', false},
    {"-objc", USE_ALWAYS, '.', false},
    {"-o", USE_REFUSED, '*', false},
    {"-fsyntax-only", USE_REFUSED, '=', false},
    {"-shared", USE_REFUSED, '=', false},
    {"--shared", USE_REFUSED, '=', false},
    {"-r", USE_REFUSED, '=', false},
    {"-run", USE_REFUSED, '=', false},
    {"-###", USE_REFUSED, '=', false},
    {"--version", USE_REFUSED, '=', false},
    {"--help", USE_REFUSED, '.', false},
    {"-dumpversion", USE_REFUSED, '=', false},
    {"-dumpmachine", USE_REFUSED, '=', false},
    {"-dumpfullversion", USE_REFUSED, '=', false},
    {"-dumpspecs", USE_REFUSED, '=', false},
    {"-print-", USE_REFUSED, '.', false},
    {"--print-", USE_REFUSED, '.', false},
    {"--compile", USE_REFUSED, '=', false},
    {"--assemble", USE_REFUSED, '=', false},
    {"--preprocess", USE_REFUSED, '=', false},
    {"--dependencies", USE_REFUSED, '=', false},
    {"--user-dependencies", USE_REFUSED, '=', false},
    {"--output", USE_REFUSED, '.', false},
    {"--target-help", USE_REFUSED, '=', false},

    {"--coverage", USE_LOST, '=', false},
    {"-coverage", USE_LOST, '=', false},
    {"-fprofile-arcs", USE_LOST, '=', false},
    {"-ftest-coverage", USE_LOST, '=', false},

    {"-x", USE_LANGUAGE, '*', false},

    /* Longer names come before the short ones that they begin with. */
    {"--include-directory=", USE_ALWAYS, '*', true},
    {"--include-directory", USE_ALWAYS, '+', true},
    {"-include", USE_ALWAYS, '+', true},
    {"-imacros", USE_ALWAYS, '+', true},
    {"-isystem", USE_ALWAYS, '*', true},
    {"-iquote", USE_ALWAYS, '*', true},
    {"-idirafter", USE_ALWAYS, '*', true},
    {"-isysroot", USE_ALWAYS, '*', true},
    {"-iwithprefixbefore", USE_ALWAYS, '*', false},
    {"-iwithprefix", USE_ALWAYS, '*', false},
    {"-iprefix", USE_ALWAYS, '*', false},
    {"-imultilib", USE_ALWAYS, '+', false},
    {"-I", USE_ALWAYS, '*', true},
    {"-D", USE_ALWAYS, '*', false},
    {"-U", USE_ALWAYS, '*', false},
    {"-A", USE_ALWAYS, '*', false},
    {"-B", USE_ALWAYS, '*', true},
    {"-F", USE_ALWAYS, '*', true},
    {"-Xpreprocessor", USE_ALWAYS, '+', false},
    {"-Xassembler", USE_ALWAYS, '+', false},
    {"-Xclang", USE_ALWAYS, '+', false},
    {"-Xarch_", USE_ALWAYS, '.', false},
    {"-mllvm", USE_ALWAYS, '+', false},
    {"-arch", USE_ALWAYS, '+', false},
    {"-target", USE_ALWAYS, '+', false},
    {"--param", USE_ALWAYS, '+', false},
    {"--sysroot", USE_ALWAYS, '+', false},
    {"-aux-info", USE_ALWAYS, '+', false},
    {"-dumpbase", USE_ALWAYS, '+', false},
    {"-dumpbase-ext", USE_ALWAYS, '+', false},
    {"-dumpdir", USE_ALWAYS, '+', false},
    {"-wrapper", USE_ALWAYS, '+', false},
    {"--config=", USE_ALWAYS, '*', true},
    {"--config", USE_ALWAYS, '+', true},
    {"-iframework", USE_ALWAYS, '*', true},

    {"-framework", USE_LINK, '+', false},
    {"-Xlinker", USE_LINK, '+', false},
    {"-Wl,", USE_LINK, '.', false},
    {"-L", USE_LINK, '*', true},
    {"-l", USE_LINK, '*', false},
    {"-T", USE_LINK, '*', true},
    {"-u", USE_LINK, '*', false},
    {"-z", USE_LINK, '*', false},
    {"-e", USE_LINK, '+', false},
    {"--entry", USE_LINK, '+', false},
    {"--entry=", USE_LINK, '.', false},
    {"-rpath", USE_LINK, '+', false},
    {"-rdynamic", USE_LINK, '=', false},
    {"-s", USE_LINK, '=', false},
    {"-pie", USE_LINK, '=', false},
    {"-no-pie", USE_LINK, '=', false},
    {"-static-pie", USE_LINK, '=', false},
    {"-static", USE_LINK, '=', false},
    {"-static-libgcc", USE_LINK, '=', false},
    {"-static-libstdc++", USE_LINK, '=', false},
    {"-static-libasan", USE_LINK, '=', false},
    {"-shared-libgcc", USE_LINK, '=', false},
    {"-nostartfiles", USE_LINK, '=', false},
    {"-nodefaultlibs", USE_LINK, '=', false},
    {"-nostdlib", USE_LINK, '=', false},
    {"-nostdlib++", USE_LINK, '=', false},
    {"-nolibc", USE_LINK, '=', false},
    {"-fuse-ld=", USE_LINK, '.', false},
    {"--ld-path=", USE_LINK, '.', false},
};

struct option classify_option(const char *word)
{
    struct option option = {USE_ALWAYS, false, false, 0};
    for (size_t i = 0; i < sizeof table / sizeof *table; i++) {
        const struct known *known = &table[i];
        size_t length = strlen(known->name);
        bool whole = strcmp(word, known->name) == 0;
        if (!whole && ((known->form != '*' && known->form != '.') || !starts_with(word, known->name)))
            continue;
        option.use = known->use;
        option.searches = known->searches;
        if (whole)
            option.separate = known->form == '+' || known->form == '*';
        else if (known->form == '*')
            option.value_at = length;
        break;
    }
    return option;
}

static bool one_of(const char *text, const char *const *names)
{
    for (; *names; names++)
        if (strcmp(text, *names) == 0)
            return true;
    return false;
}

enum file_kind classify_file(const char *path)
{
    static const char *const cxx[] = {".cc", ".cp", ".cxx", ".cpp", ".c++", ".C", ".CPP", NULL};
    static const char *const other[] = {".s", ".S", ".sx", ".i", ".m", ".mi", NULL};
    static const char *const other_cxx[] = {".ii", ".mm", ".M", ".mii", NULL};
    static const char *const header[] = {".h",   ".H",   ".hh",  ".hp", ".hxx", ".hpp",
                                         ".HPP", ".h++", ".tcc", ".gch", ".pch", NULL};
    static const char *const link[] = {".o",   ".a",   ".so", ".obj", ".lib",
                                       ".lo",  ".la",  ".dylib", ".tbd", ".dll", NULL};

    const char *name = base_name(path);
    while (*name == '.') /* a hidden file is not a file with an extension */
        name++;
    const char *extension = strrchr(name, '.');
    if (!extension || strcmp(extension, ".c") == 0)
        return FILE_C;
    if (one_of(extension, cxx))
        return FILE_CXX;
    if (one_of(extension, other))
        return FILE_OTHER_SOURCE;
    if (one_of(extension, other_cxx))
        return FILE_OTHER_CXX;
    if (one_of(extension, header))
        return FILE_HEADER;
    if (one_of(extension, link))
        return FILE_LINK;

    /* libname.so.1.2 */
    const char *shared = strstr(name, ".so.");
    if (shared) {
        const char *rest = shared + 4;
        while (isdigit((unsigned char)*rest) || *rest == '.')
            rest++;
        if (!*rest)
            return FILE_LINK;
    }
    return FILE_UNKNOWN;
}

bool language_is_cxx(const char *language)
{
    return starts_with(language, "c++") || starts_with(language, "objective-c++");
}
