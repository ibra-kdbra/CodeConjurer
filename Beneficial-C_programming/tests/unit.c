/* Checks of the parts that need no compiler. Prints each failed check; the exit status is 1 if there was one. */
#include "digest.h"
#include "makefile.h"
#include "options.h"
#include "record.h"
#include "words.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int checks, failures;

#define CHECK(condition) check(condition, #condition, __LINE__)

static void check(bool good, const char *text, int line)
{
    checks++;
    if (!good) {
        failures++;
        printf("unit.c:%d: failed: %s\n", line, text);
    }
}

static bool same(const char *a, const char *b)
{
    if (a && b && strcmp(a, b) == 0)
        return true;
    printf("  '%s' is not '%s'\n", a ? a : "(null)", b ? b : "(null)");
    return false;
}

/* The words in the form <one><two>, patterns are marked with a star behind the word. */
static const char *split(const char *text, bool lines)
{
    struct words words = {0};
    const char *wrong = split_words(text, lines, &words);
    if (wrong)
        return wrong;
    struct buffer result = {0};
    buffer_text(&result, "");
    for (size_t i = 0; i < words.count; i++)
        buffer_text(&result, joined("<", words.item[i].text, ">", words.item[i].pattern ? "*" : "", NULL));
    return result.data;
}

static void test_words(void)
{
    CHECK(same(split("", false), ""));
    CHECK(same(split(" \t ", false), ""));
    CHECK(same(split("main.c -O3\t-lm", false), "<main.c><-O3><-lm>"));
    CHECK(same(split("'my prog.c' util.c", false), "<my prog.c><util.c>"));
    CHECK(same(split("main.c -DTITLE='\"Two words\"'", false), "<main.c><-DTITLE=\"Two words\">"));
    CHECK(same(split("main.c -I 'my inc'", false), "<main.c><-I><my inc>"));
    CHECK(same(split("$(date) `x` ; & | < >", false), "<$(date)><`x`><;><&><|><<><>>"));
    CHECK(same(split("a\\ b \\'c\\' \\\\", false), "<a b><'c'><\\>"));
    CHECK(same(split("\"a\\\"b\\\\c\\$d\\`e\\f\"", false), "<a\"b\\c$d`e\\f>"));
    CHECK(same(split("'a\\' b", false), "<a\\><b>"));
    CHECK(same(split("'' \"\" x''y", false), "<><><xy>"));
    CHECK(same(split("end\\", false), "<end\\>"));
    CHECK(same(split("a\nb", false), "<a\nb>"));
    CHECK(same(split("a\nb\r\nc", true), "<a><b><c>"));
    CHECK(same(split("'open", false), "unclosed quote"));
    CHECK(same(split("a \"open'", false), "unclosed quote"));
    CHECK(same(split("*.c a?b [ab].c", false), "<*.c>*<a?b>*<[ab].c>*"));
    CHECK(same(split("'*.c' \\? \"[ab]\" [ ] ]a[", false), "<*.c><?><[ab]><[><]><]a[>"));

    struct words words = {0};
    split_words("'*'a*", false, &words);
    CHECK(words.count == 1 && same(words.item[0].pattern, "\\*a*"));

    CHECK(same(shell_quoted("plain-1.c"), "plain-1.c"));
    CHECK(same(shell_quoted(""), "''"));
    CHECK(same(shell_quoted("a b"), "'a b'"));
    CHECK(same(shell_quoted("it's"), "'it'\\''s'"));
}

static const char *digest_of(const char *bytes, size_t size, size_t step)
{
    static char text[DIGEST_TEXT];
    struct digest digest;
    digest_start(&digest);
    for (size_t at = 0; at < size; at += step)
        digest_add(&digest, bytes + at, size - at < step ? size - at : step);
    digest_end(&digest, text);
    return text;
}

static void test_digest(void)
{
    /* Expected values from an independent implementation: hashlib.blake2b(data, digest_size=32) of Python. */
    static char pattern[1000];
    for (size_t i = 0; i < sizeof pattern; i++)
        pattern[i] = (char)(i % 251);
    static const struct {
        size_t size;
        const char *digest;
    } known[] = {
        {0, "0e5751c026e543b2e8ab2eb06099daa1d1e5df47778f7787faab45cdf12fe3a8"},
        {1, "03170a2e7597b7b7e3d84c05391d139a62b157e78786d8c082f29dcf4c111314"},
        {127, "f2fe67ff342e21b8f45e8f2e0bcd1d9243245d50ee6c78042e9c491388791c72"},
        {128, "c3582f71ebb2be66fa5dd750f80baae97554f3b015663c8be377cfcb2488c1d1"},
        {129, "f7f3c46ba2564ff4c4c162da1f5b605f9f1c4aa6a20652a9f9a337c1a2f5b9c9"},
        {256, "582f782226018ec33076bd8d1c42413530ac7e1126260ffc0f306ba3befc3f24"},
        {1000, "b372d0608f720c8c3dd41e9c8eecb10143b41abe520b616607e754bf79c08331"},
    };
    for (size_t i = 0; i < sizeof known / sizeof *known; i++) {
        CHECK(same(digest_of(pattern, known[i].size, 1000), known[i].digest));
        CHECK(same(digest_of(pattern, known[i].size, 7), known[i].digest));
        CHECK(same(digest_of(pattern, known[i].size, 128), known[i].digest));
    }
    CHECK(same(digest_of("abc", 3, 3), "bddd813c634239723171ef3fee98579b94964e3bb1cb3e427262c8c068d52319"));

    struct digest one, two;
    char a[DIGEST_TEXT], b[DIGEST_TEXT];
    digest_start(&one);
    digest_field(&one, "ab");
    digest_field(&one, "c");
    digest_end(&one, a);
    digest_start(&two);
    digest_field(&two, "a");
    digest_field(&two, "bc");
    digest_end(&two, b);
    CHECK(strcmp(a, b) != 0);
}

static const char *rule(bool (*reader)(const struct buffer *, struct list *), const char *text)
{
    struct buffer content = {0}, result = {0};
    struct list files = {0};
    buffer_text(&content, text);
    if (!reader(&content, &files))
        return "no list";
    buffer_text(&result, "");
    for (size_t i = 0; i < files.count; i++)
        buffer_text(&result, joined("<", files.item[i], ">", NULL));
    return result.data;
}

static void test_lists(void)
{
    CHECK(same(rule(read_make_rule, "c: a.c b.h \\\n c.h\n"), "<a.c><b.h><c.h>"));
    CHECK(same(rule(read_make_rule, "c: d\\ p/a\\ b$$\\#.h x\\:y\n"), "<d p/a b$#.h><x:y>"));
    CHECK(same(rule(read_make_rule, "c: n\nl/a.c n\nl/b.h\n"), "<n\nl/a.c><n\nl/b.h>"));
    CHECK(same(rule(read_make_rule, "c: a\\b.c a\\\\\\ b\n"), "<a\\b.c><a\\ b>"));
    CHECK(same(rule(read_make_rule, "c:\n"), ""));
    CHECK(same(rule(read_make_rule, "nothing"), "no list"));
    CHECK(same(rule(read_make_rule, ""), "no list"));
    CHECK(same(rule(read_linker_rule, "out: \\\n  /lib/a b.o \\\n  $x.a\n\n/lib/a b.o:\n\n$x.a:\n"), "</lib/a b.o><$x.a>"));
    CHECK(same(rule(read_linker_rule, "out:"), "no list"));
    CHECK(same(rule(read_arrow_lines, "tcc version 1\n-> a.c\n->  b q.h\n->   /c.h\n->  b q.h\n<- a.o\n"),
               "<a.c><b q.h></c.h>"));
    CHECK(same(rule(read_arrow_lines, "-> last"), "<last>"));
    CHECK(same(rule(read_arrow_lines, "nothing\n"), "no list"));
}

static void test_options(void)
{
    CHECK(classify_option("-c").use == USE_REFUSED);
    CHECK(classify_option("-o").use == USE_REFUSED);
    CHECK(classify_option("-oname").use == USE_REFUSED);
    CHECK(classify_option("-MD").use == USE_REFUSED);
    CHECK(classify_option("-MFx").use == USE_REFUSED);
    CHECK(classify_option("-coverage").use == USE_LOST && classify_option("--coverage").use == USE_LOST);
    CHECK(classify_option("--output=x").use == USE_REFUSED && classify_option("--compile").use == USE_REFUSED);
    CHECK(classify_option("--include-directory").separate && classify_option("--include-directory=x").searches);
    CHECK(classify_option("-O3").use == USE_ALWAYS && !classify_option("-O3").separate);
    CHECK(classify_option("-x").use == USE_LANGUAGE && classify_option("-x").separate);
    CHECK(classify_option("-xc++").value_at == 2 && !classify_option("-xc++").separate);
    CHECK(classify_option("-I").separate && classify_option("-I").searches);
    CHECK(classify_option("-Iinc").value_at == 2 && !classify_option("-Iinc").separate);
    CHECK(classify_option("-include").separate && classify_option("-iquote").separate);
    CHECK(classify_option("-isysteminc").value_at == 8);
    CHECK(classify_option("-lm").use == USE_LINK && classify_option("-Wl,-z,now").use == USE_LINK);
    CHECK(classify_option("-Xlinker").separate && classify_option("-framework").separate);
    CHECK(classify_option("-static").use == USE_LINK && !classify_option("-static").separate);
    CHECK(classify_option("-save-temps").use == USE_ALWAYS);
    CHECK(classify_option("--param").separate && !classify_option("--param=a=1").separate);

    CHECK(classify_file("a.c") == FILE_C && classify_file("dir.d/tool") == FILE_C && classify_file(".tool") == FILE_C);
    static const char *const cxx[] = {"a.cc", "a.cp", "a.cxx", "a.cpp", "a.c++", "a.C", "a.CPP"};
    for (size_t i = 0; i < sizeof cxx / sizeof *cxx; i++)
        CHECK(classify_file(cxx[i]) == FILE_CXX);
    CHECK(classify_file("a.h") == FILE_HEADER && classify_file("a.hpp") == FILE_HEADER);
    CHECK(classify_file("a.S") == FILE_OTHER_SOURCE && classify_file("a.ii") == FILE_OTHER_CXX);
    CHECK(classify_file("a.o") == FILE_LINK && classify_file("liba.so.1.2") == FILE_LINK);
    CHECK(classify_file("liba.so.x") == FILE_UNKNOWN && classify_file("a.txt") == FILE_UNKNOWN);
}

static void test_record(void)
{
    char path[] = "unit-XXXXXX";
    int descriptor = mkstemp(path);
    CHECK(descriptor >= 0 && write_all(descriptor, "text", 4));
    struct stat status;
    fstat(descriptor, &status);
    close(descriptor);

    struct record record = {.start = change_time(&status), .directory = "dir", .program = "a b\n.c", .size = 12};
    memset(record.digest, 'a', 64);
    buffer_add(&record.messages, "x\0y", 3);
    record_file(&record, path);
    record_file(&record, path);
    record_status(&record, path);
    record_absence(&record, "no/such/file");
    record_absence(&record, "no/such/file");
    record_absence(&record, path);
    record_program(&record, "sh");
    record_existence(&record, ".");
    record_existence(&record, "nothing");
    CHECK(record.count == 5 && !record.obstacle);
    CHECK(!broken_fact(&record));

    struct buffer file = {0};
    struct record copy;
    write_record(&record, &file);
    CHECK(parse_record(&copy, &file));
    CHECK(same(copy.directory, "dir") && same(copy.program, "a b\n.c") && copy.size == 12 && copy.count == 5);
    CHECK(copy.messages.size == 3 && memcmp(copy.messages.data, "x\0y", 3) == 0);
    CHECK(!broken_fact(&copy));
    CHECK(parse_record_head(&copy, &file) && same(copy.program, "a b\n.c"));

    /* Every shortened file and every changed byte has to be noticed. */
    int accepted = 0;
    for (size_t size = 0; size < file.size; size++) {
        struct buffer part = {.data = keep_bytes(file.data, size), .size = size};
        accepted += parse_record(&copy, &part);
        parse_record_head(&copy, &part);
    }
    CHECK(accepted == 0);
    for (size_t i = 0; i < file.size; i++) {
        struct buffer changed = {.data = keep_bytes(file.data, file.size), .size = file.size};
        changed.data[i] ^= 1;
        accepted += parse_record(&copy, &changed);
        parse_record_head(&copy, &changed);
    }
    CHECK(accepted == 0);

    parse_record(&copy, &file);
    descriptor = open(path, O_WRONLY);
    CHECK(write_all(descriptor, "TEXT", 4));
    close(descriptor);
    CHECK(same(broken_fact(&copy), path));
    unlink(path);
    CHECK(same(broken_fact(&copy), path));

    struct record late = {.start = {1, 0}};
    record_file(&late, "/etc/passwd");
    CHECK(late.obstacle != NULL);
}

static void test_base(void)
{
    struct set set = {0};
    for (int i = 0; i < 1000; i++)
        CHECK(set_add(&set, formatted("%d", i)));
    CHECK(set.count == 1000 && !set_add(&set, "77") && set_has(&set, "999") && !set_has(&set, "1000"));
    CHECK(same(directory_part("a/b/c.c"), "a/b/") && same(directory_part("c.c"), "") && same(directory_part("/c"), "/"));
    CHECK(same(in_directory("a", "b"), "a/b") && same(in_directory("", "b"), "b") && same(in_directory("/", "b"), "/b"));
    CHECK(remove_tree("no-such-tree"));
}

int main(void)
{
    test_base();
    test_words();
    test_digest();
    test_lists();
    test_options();
    test_record();
    printf("%d checks, %d failed\n", checks, failures);
    return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
