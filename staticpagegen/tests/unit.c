/* Tests of the single modules. No dependencies; prints each failed check and returns 1 if there is any. */
#include "platform.h"

#include "files.h"
#include "options.h"
#include "publish.h"
#include "source.h"
#include "state.h"
#include "template.h"
#include "text.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static unsigned long checks, failures;

#define CHECK(condition) check((condition), #condition, __LINE__)
#define CHECK_TEXT(actual, expected) check_text((actual), (expected), __LINE__)

static void check(bool good, const char *what, int line)
{
    checks++;
    if (!good) {
        failures++;
        fprintf(stderr, "unit.c:%d: failed: %s\n", line, what);
    }
}

static void check_text(const char *actual, const char *expected, int line)
{
    checks++;
    if (strcmp(actual, expected) != 0) {
        failures++;
        fprintf(stderr, "unit.c:%d: expected \"%s\"\n           but got  \"%s\"\n", line, expected, actual);
    }
}

/* The same numbers in every run. */
static uint32_t random_state = 20260101;

static uint32_t random_below(uint32_t limit)
{
    random_state ^= random_state << 13;
    random_state ^= random_state >> 17;
    random_state ^= random_state << 5;
    return random_state % limit;
}

/* ---- Text ---- */

#define REPLACED "\xEF\xBF\xBD"

typedef void convert(struct buf *, const char *, size_t);

static void check_convert(convert *function, const char *in, size_t length, const char *expected, int line)
{
    struct buf out = {0};

    function(&out, in, length);
    check_text(buf_text(&out), expected, line);
    buf_free(&out);
}

#define CONVERTS(function, in, expected) check_convert((function), (in), sizeof(in) - 1, (expected), __LINE__)

static void test_escaping(void)
{
    CONVERTS(text_add_url, "a&b <c>#1?.txt", "a%26b%20%3Cc%3E%231%3F.txt");
    CONVERTS(text_add_url, "100%25", "100%2525");
    CONVERTS(text_add_url, "x:y", "x%3Ay");
    CONVERTS(text_add_url, "q\"uote", "q%22uote");
    CONVERTS(text_add_url, "\xFF\xFE", "%FF%FE");
    CONVERTS(text_add_url, "AZaz09-._~", "AZaz09-._~");
    CONVERTS(text_add_url, "a/b\n\t'\\", "a%2Fb%0A%09%27%5C");

    CONVERTS(text_add_xml, "a&b <c>#1?.txt", "a&amp;b &lt;c&gt;#1?.txt");
    CONVERTS(text_add_xml, "q\"u'ote", "q&quot;u&#39;ote");
    CONVERTS(text_add_xml, "\xFF\xFE", REPLACED REPLACED);
    CONVERTS(text_add_xml, "a\nb\rc\td", "a" REPLACED "b" REPLACED "c" REPLACED "d");
    CONVERTS(text_add_xml, "\x01\x1F\x7F", REPLACED REPLACED "\x7F");
    CONVERTS(text_add_xml, "gr\xC3\xBC\xC3\x9F \xF0\x9F\x8C\x8D", "gr\xC3\xBC\xC3\x9F \xF0\x9F\x8C\x8D");
    CONVERTS(text_add_xml, "\xEF\xBF\xBE\xEF\xBF\xBF", REPLACED REPLACED);         /* U+FFFE, U+FFFF */
    CONVERTS(text_add_xml, "\xC0\xAF", REPLACED REPLACED);                          /* overlong slash */
    CONVERTS(text_add_xml, "\xED\xA0\x80", REPLACED REPLACED REPLACED);             /* surrogate */
    CONVERTS(text_add_xml, "\xF4\x90\x80\x80", REPLACED REPLACED REPLACED REPLACED); /* above U+10FFFF */
    CONVERTS(text_add_xml, "\xE2\x82", REPLACED REPLACED);                          /* cut off */
    CONVERTS(text_add_xml, "", "");

    CONVERTS(text_add_menu, "a|b||", "a\\|b\\|\\|");
    CONVERTS(text_add_menu, "\\ <&> \xFF", "\\ <&> \xFF");
    CONVERTS(text_add_menu, "a\tb\nc\r", "a" REPLACED "b" REPLACED "c" REPLACED);
    CHECK(text_fits_menu("a|b\\", 4));
    CHECK(!text_fits_menu("a\tb", 3));
    CHECK(!text_fits_menu("a\nb", 3));
    CHECK(!text_fits_menu("a\rb", 3));

    CONVERTS(text_add_visible, "a\x1B[31mb\n\r\t\\", "a\\x1b[31mb\\n\\r\\t\\\\");
    CONVERTS(text_add_visible, "\xC2\x9B \xC3\xBC \xFF", "\\xc2\\x9b \xC3\xBC \\xff");
}

static void test_url_round_trip(void)
{
    struct buf url = {0}, back = {0};
    char all[256];
    int i;

    for (i = 0; i < 256; i++)
        all[i] = (char)(unsigned char)i;
    text_add_url(&url, all, sizeof all);
    CHECK(text_decode_url(&back, url.data, url.len));
    CHECK(back.len == sizeof all && memcmp(back.data, all, sizeof all) == 0);
    CHECK(!text_decode_url(&back, "%", 1));
    CHECK(!text_decode_url(&back, "%2", 2));
    CHECK(!text_decode_url(&back, "%2f", 3)); /* only one way to write each byte */
    CHECK(!text_decode_url(&back, "%41", 3));
    CHECK(!text_decode_url(&back, "a b", 3));
    CHECK(!text_decode_url(&back, "a/b", 3));
    buf_free(&url);
    buf_free(&back);
}

static void test_kinds_of_files(void)
{
    char block[8192];

    CHECK(text_item_type("a.gif") == 'g');
    CHECK(text_item_type("a.b.PNG") == 'I');
    CHECK(text_item_type("a.jpeg") == 'I');
    CHECK(text_item_type("a.html") == 'h');
    CHECK(text_item_type("index.xhtml") == 'h');
    CHECK(text_item_type("a.txt") == '0');
    CHECK(text_item_type("a.c") == '0');
    CHECK(text_item_type("a.tar.gz") == '9');
    CHECK(text_item_type("a.pdf") == '9');
    CHECK(text_item_type("README") == '\0');
    CHECK(text_item_type("a.") == '\0');
    CHECK(text_item_type(".gif") == '\0');
    CHECK(text_item_type("a.unknown") == '\0');
    CHECK(text_item_type("a.gif png") == '\0');
    CHECK(text_item_type("a.htm html") == '\0');
    CHECK(text_item_type("a.averyveryverylongextension") == '\0');

    CHECK(!text_is_binary("", 0, false));
    CHECK(!text_is_binary("plain\n", 6, false));
    CHECK(text_is_binary("a\0b", 3, false));
    CHECK(text_is_binary("a\xFF", 2, false));
    CHECK(text_is_binary("a\xFF", 2, true));
    CHECK(text_is_binary("a\xE2\x82", 3, false));
    CHECK(!text_is_binary("a\xE2\x82", 3, true)); /* the rest of the character may follow */
    CHECK(!text_is_binary("\xF0\x9F\x8C", 3, true));
    CHECK(!text_is_binary("\xE0", 1, true));
    CHECK(!text_is_binary("\xED", 1, true));
    CHECK(text_is_binary("\xE0\x80", 2, true));
    CHECK(text_is_binary("\xF0\x9F\x8C\x20", 4, true));
    memset(block, 'x', sizeof block);
    memcpy(block + sizeof block - 2, "\xE2\x82", 2);
    CHECK(!text_is_binary(block, sizeof block, true));
    CHECK(text_is_binary(block, sizeof block, false));
}

static void check_time(time_t when, const char *expected, int line)
{
    struct buf out = {0};

    text_add_time(&out, when);
    check_text(buf_text(&out), expected, line);
    buf_free(&out);
}

static void test_small_things(void)
{
    struct buf out = {0};

    check_time(0, "1970-01-01T00:00:00Z", __LINE__);
    check_time(951827696, "2000-02-29T12:34:56Z", __LINE__);
    check_time(-1, "1969-12-31T23:59:59Z", __LINE__);
    if (sizeof(time_t) > 4) {
        check_time((time_t)253402300800, "10000-01-01T00:00:00Z", __LINE__);
        check_time((time_t)INT64_MAX, "", __LINE__);
    }
    CHECK(text_has_control("a\tb"));
    CHECK(text_has_control("a\x7F"));
    CHECK(text_has_control("\xC2\x85"));
    CHECK(!text_has_control("gr\xC3\xBC\xC3\x9F \xFF"));
    CHECK(text_checksum("123456789", 9) == 0xCBF43926U); /* check value of the CRC-32 definition */
    buf_num(&out, INT64_MIN);
    buf_byte(&out, ' ');
    buf_unum(&out, UINT64_MAX);
    CHECK_TEXT(out.data, "-9223372036854775808 18446744073709551615");
    buf_free(&out);
}

/* ---- Templates ---- */

static const struct page_entry entries[] = {
    {"a dir", true, 0, 0, '1'},
    {"back\\", true, 0, 86400, '1'},
    {"b&c|.txt", false, 12, 951827696, '0'},
};

static struct page sample_page(void)
{
    struct page page;

    memset(&page, 0, sizeof page);
    page.title = "T & |";
    page.path = "/x<y/z/";
    page.host = "host";
    page.port = "70";
    page.entries = entries;
    page.dir_count = 2;
    page.file_count = 1;
    return page;
}

static void check_render(enum kind kind, const struct page *page, const char *text, const char *expected, int line)
{
    struct template_error error;
    struct template *t;

    memset(&error, 0, sizeof error);
    t = template_parse(kind, text, strlen(text), &error);
    if (t == NULL) {
        check(false, buf_text(&error.reason), line);
    } else {
        struct buf out = {0};

        template_render(t, page, &out);
        check_text(buf_text(&out), expected, line);
        buf_free(&out);
    }
    template_free(t);
    buf_free(&error.reason);
}

#define RENDERS(kind, text, expected) check_render((kind), &page, (text), (expected), __LINE__)

static void test_placeholders(void)
{
    struct page page = sample_page();

    RENDERS(KIND_WEB, "{{title}}", "T &amp; |");
    RENDERS(KIND_WEB, "{{path}}", "/x&lt;y/z/");
    RENDERS(KIND_WEB, "{{root_url}}", "../../index.xhtml");
    RENDERS(KIND_WEB, "{{generator}}", PROGRAM_NAME " " PROGRAM_VERSION);
    RENDERS(KIND_WEB, "{{dir_count}} {{file_count}}", "2 1");
    RENDERS(KIND_WEB, "{{#parent}}yes{{/parent}}{{^parent}}no{{/parent}}", "yes");
    RENDERS(KIND_WEB, "{{parent_url}}", "../index.xhtml");
    RENDERS(KIND_WEB, "{{#dirs}}[{{name}}]{{/dirs}}", "[a dir][back\\]");
    RENDERS(KIND_WEB, "{{#files}}[{{name}}]{{/files}}", "[b&amp;c|.txt]");
    RENDERS(KIND_WEB, "{{#entries}}[{{url}}]{{/entries}}",
            "[a%20dir/index.xhtml][back%5C/index.xhtml][b%26c%7C.txt]");
    RENDERS(KIND_WEB, "{{#entries}}{{#is_dir}}d{{/is_dir}}{{^is_dir}}f{{/is_dir}}{{/entries}}", "ddf");
    RENDERS(KIND_WEB, "{{#entries}}<{{size}}>{{/entries}}", "<><><12>");
    RENDERS(KIND_WEB, "{{#entries}}{{modified}} {{/entries}}",
            "1970-01-01T00:00:00Z 1970-01-02T00:00:00Z 2000-02-29T12:34:56Z ");
    RENDERS(KIND_WEB, "{{#has_entries}}e{{/has_entries}}{{#has_dirs}}d{{/has_dirs}}{{#has_files}}f{{/has_files}}", "edf");

    RENDERS(KIND_GOPHER, "{{title}}|{{path}}", "T & \\||/x<y/z/");
    RENDERS(KIND_GOPHER, "{{host}} {{port}}", "host 70");
    RENDERS(KIND_GOPHER, "{{root_url}} {{parent_url}}", "/ /x<y/");
    RENDERS(KIND_GOPHER, "{{#entries}}{{type}} {{url}},{{/entries}}",
            "1 /x<y/z/a dir/,1 /x<y/z/back\\/,0 /x<y/z/b&c\\|.txt,");
    /* The backslash must not take away the meaning of the separator. */
    RENDERS(KIND_GOPHER, "{{#dirs}}{{name}}|{{/dirs}}", "a dir|back\\ |");
    RENDERS(KIND_GOPHER, "{{#dirs}}{{name}}{{#is_dir}}|{{/is_dir}}{{/dirs}}", "a dir|back\\ |");
    RENDERS(KIND_GOPHER, "{{#dirs}}{{name}}/|{{/dirs}}", "a dir/|back\\/|");
    page.title = "end\\";
    RENDERS(KIND_GOPHER, "[1|{{title}}|x]", "[1|end\\ |x]");
    RENDERS(KIND_WEB, "{{title}}|", "end\\|");
    page.path = "/a\tb/c/";
    RENDERS(KIND_GOPHER, "{{parent_url}} {{path}}", "/ /a" REPLACED "b/c/");

    page = sample_page();
    page.path = "/";
    page.entries = NULL;
    page.dir_count = 0;
    page.file_count = 0;
    RENDERS(KIND_WEB, "{{root_url}}|{{parent_url}}|{{path}}", "index.xhtml||/");
    RENDERS(KIND_GOPHER, "{{root_url}}|{{parent_url}}|{{path}}", "/||/");
    RENDERS(KIND_WEB, "{{#parent}}yes{{/parent}}{{^parent}}no{{/parent}}", "no");
    RENDERS(KIND_WEB, "{{#entries}}x{{name}}{{/entries}}{{^entries}}none{{/entries}}", "none");
    RENDERS(KIND_WEB, "{{#dirs}}x{{/dirs}}{{^dirs}}a{{/dirs}}{{#files}}x{{/files}}{{^files}}b{{/files}}", "ab");
    RENDERS(KIND_WEB, "{{^has_entries}}e{{/has_entries}}{{^has_dirs}}d{{/has_dirs}}{{^has_files}}f{{/has_files}}", "edf");
}

static void test_template_layout(void)
{
    struct page page = sample_page();

    RENDERS(KIND_WEB, "", "");
    RENDERS(KIND_WEB, "no tags } {a} }}\n", "no tags } {a} }}\n");
    RENDERS(KIND_WEB, "{{ dir_count\t}}{{\n#\n dirs \n}}x{{ / dirs }}", "2xx");
    RENDERS(KIND_WEB, "a{{! a {{ comment }}b", "ab");
    RENDERS(KIND_WEB, "{{dir_count}}}", "2}");
    /* A tag that is alone on a line takes the line with it. */
    RENDERS(KIND_WEB, "a\n  {{#dirs}}  \n- {{name}}\n\t{{/dirs}}\nb\n", "a\n- a dir\n- back\\\nb\n");
    RENDERS(KIND_WEB, "{{#dirs}}\r\nx\r\n{{/dirs}}\r\n", "x\r\nx\r\n");
    RENDERS(KIND_WEB, "a\n{{! alone }}\nb", "a\nb");
    RENDERS(KIND_WEB, "a\n{{! two\nlines }}\nb", "a\nb");
    RENDERS(KIND_WEB, "a\n{{! at the end }}", "a\n");
    RENDERS(KIND_WEB, "a\n {{! at the end }} ", "a\n");
    /* Not alone: text, a value or a second tag on the line. */
    RENDERS(KIND_WEB, "x {{! c }}\ny", "x \ny");
    RENDERS(KIND_WEB, "{{! c }} x\ny", " x\ny");
    RENDERS(KIND_WEB, "{{dir_count}}\n", "2\n");
    RENDERS(KIND_WEB, "{{#parent}} {{/parent}}\n", " \n");
    RENDERS(KIND_WEB, "{{#parent}}\n{{#dirs}}\nx\n{{/dirs}}\n{{/parent}}\n", "x\nx\n");
}

static void check_reject(enum kind kind, const char *text, size_t length, size_t line, size_t column,
                         const char *reason, int source_line)
{
    struct template_error error;
    struct template *t;

    memset(&error, 0, sizeof error);
    t = template_parse(kind, text, length, &error);
    check(t == NULL, text, source_line);
    if (t == NULL) {
        check_text(buf_text(&error.reason), reason, source_line);
        if (error.line != line || error.column != column) {
            fprintf(stderr, "unit.c:%d: position %zu:%zu\n", source_line, error.line, error.column);
            check(false, "position of the error", source_line);
        }
    }
    template_free(t);
    buf_free(&error.reason);
}

#define REJECTS(kind, text, line, column, reason) \
    check_reject((kind), (text), sizeof(text) - 1, (line), (column), (reason), __LINE__)

static void test_template_errors(void)
{
    struct buf deep = {0};
    int i;

    REJECTS(KIND_WEB, "a\nb {{nonsense}}", 2, 3, "unknown placeholder \"nonsense\"");
    REJECTS(KIND_WEB, "\n\n  {{title", 3, 3, "the tag is not closed; }} is missing");
    REJECTS(KIND_WEB, "{{title}", 1, 1, "the tag is not closed; }} is missing");
    REJECTS(KIND_WEB, "{{! comment", 1, 1, "the tag is not closed; }} is missing");
    REJECTS(KIND_WEB, "x{{#dirs}}\n{{name}}", 1, 2, "the section \"dirs\" is not closed");
    REJECTS(KIND_WEB, "x\n{{/dirs}}", 2, 1, "the section \"dirs\" is closed but was not opened");
    REJECTS(KIND_WEB, "{{#dirs}}\n{{#parent}}{{/dirs}}{{/parent}}", 2, 12,
            "the section \"dirs\" is closed here, but \"parent\" from line 2, column 1 is still open");
    REJECTS(KIND_WEB, "{{#dirs}}{{/}}", 1, 10,
            "the section \"\" is closed here, but \"dirs\" from line 1, column 1 is still open");
    REJECTS(KIND_WEB, "{{}}", 1, 1, "the tag has no name");
    REJECTS(KIND_WEB, "{{{title}}}", 1, 1, "\"{title\" is not a name; names consist of a-z, 0-9 and _");
    REJECTS(KIND_WEB, "{{&title}}", 1, 1, "\"&title\" is not a name; names consist of a-z, 0-9 and _");
    REJECTS(KIND_WEB, "{{>/etc/passwd}}", 1, 1, "\">/etc/passwd\" is not a name; names consist of a-z, 0-9 and _");
    REJECTS(KIND_WEB, "{{a\x1B}}", 1, 1, "\"a\\x1b\" is not a name; names consist of a-z, 0-9 and _");
    REJECTS(KIND_WEB, "{{name}}", 1, 1, "\"name\" can only be used inside of entries, dirs or files");
    REJECTS(KIND_WEB, "{{^dirs}}{{name}}{{/dirs}}", 1, 10, "\"name\" can only be used inside of entries, dirs or files");
    REJECTS(KIND_WEB, "{{#is_dir}}{{/is_dir}}", 1, 1, "\"is_dir\" can only be used inside of entries, dirs or files");
    REJECTS(KIND_WEB, "{{host}}", 1, 1, "\"host\" exists only in Gopher templates");
    REJECTS(KIND_WEB, "{{#files}}{{type}}{{/files}}", 1, 11, "\"type\" exists only in Gopher templates");
    REJECTS(KIND_WEB, "{{#title}}{{/title}}", 1, 1, "\"title\" is a value and cannot be used as a section");
    REJECTS(KIND_WEB, "{{dirs}}", 1, 1, "\"dirs\" is not a value; use it as a section");
    REJECTS(KIND_WEB, "{{parent}}", 1, 1, "\"parent\" is not a value; use it as a section");
    REJECTS(KIND_WEB, "{{#dirs}}{{#files}}{{/files}}{{/dirs}}", 1, 10, "the list \"files\" is inside of another list");
    REJECTS(KIND_WEB, "ab\nc\0d", 2, 2, "the template contains a NUL byte");
    REJECTS(KIND_WEB, "{{a b c d e f g h i j k l m n o p q r s t u v w}}", 1, 1,
            "\"a b c d e f g h i j k l m n o p q r s t ...\" is not a name; names consist of a-z, 0-9 and _");

    for (i = 0; i < TEMPLATE_MAX_DEPTH; i++)
        buf_str(&deep, "{{#parent}}");
    for (i = 0; i < TEMPLATE_MAX_DEPTH; i++)
        buf_str(&deep, "{{/parent}}");
    {
        struct page page = sample_page();

        RENDERS(KIND_WEB, deep.data, "");
    }
    buf_clear(&deep);
    for (i = 0; i < 100000; i++)
        buf_str(&deep, "{{#parent}}");
    check_reject(KIND_WEB, deep.data, deep.len, 1, TEMPLATE_MAX_DEPTH * strlen("{{#parent}}") + 1,
                 "the section \"parent\" is nested too deeply", __LINE__);
    buf_free(&deep);
}

/* Any text is either rejected with a position inside of it or can be rendered. */
static void test_template_noise(void)
{
    static const char *const pieces[] = {
        "{{", "}}", "{", "}", "#", "^", "/", "!", " ", "\n", "\r\n", "title", "name", "dirs", "files", "entries", "parent",
        "is_dir", "url", "x", "{{#dirs}}", "{{/dirs}}", "{{#entries}}", "{{/entries}}", "{{name}}", "{{url}}", "{{title}}",
        "{{#parent}}", "{{/parent}}", "{{^files}}", "{{/files}}", "\xC3", "|", "\\"};
    const struct page page = sample_page();
    unsigned long accepted = 0;
    int round;

    for (round = 0; round < 20000; round++) {
        const enum kind kind = random_below(2) == 0 ? KIND_WEB : KIND_GOPHER;
        struct template_error error;
        struct template *t;
        struct buf text = {0};
        uint32_t left = random_below(12);

        while (left-- > 0) {
            if (random_below(8) == 0)
                buf_byte(&text, (char)(unsigned char)random_below(256));
            else
                buf_str(&text, pieces[random_below(sizeof pieces / sizeof pieces[0])]);
        }
        memset(&error, 0, sizeof error);
        t = template_parse(kind, buf_text(&text), text.len, &error);
        if (t != NULL) {
            struct buf out = {0};

            template_render(t, &page, &out);
            accepted++;
            buf_free(&out);
        } else {
            CHECK(error.reason.len > 0 && error.line >= 1 && error.column >= 1 && error.column <= text.len + 1);
        }
        template_free(t);
        buf_free(&error.reason);
        buf_free(&text);
    }
    CHECK(accepted > 1000 && accepted < 19000);
}

/* ---- State ---- */

static struct node *add(struct node *dir, const char *name, enum thing thing)
{
    struct node *node = node_new(dir, name, strlen(name));

    dir->children = mem_resize(dir->children, dir->child_count + 1, sizeof(struct node *));
    node->index = dir->child_count;
    dir->children[dir->child_count++] = node;
    node->have = thing;
    node->have_stamp.ino = 7 + node->index;
    node->have_stamp.size = 5;
    node->have_stamp.modified = -3;
    node->have_stamp.modified_ns = 999999999;
    node->have_stamp.changed = 1700000000;
    return node;
}

static void make_sample(struct state *s)
{
    struct node *web, *dir, *node;

    memset(s, 0, sizeof *s);
    memcpy(s->token, "0123456789abcdef0123456789abcdef", TOKEN_LENGTH);
    web = s->trees[KIND_WEB] = node_new(NULL, "", 0);
    web->have = DIRECTORY;
    node = add(web, "\n \xFF%", COPY);
    node->binary = true;
    node->recent = true;
    node->source_known = true;
    node->source_stamp = node->have_stamp;
    dir = add(web, "d", DIRECTORY);
    add(add(dir, "deep", DIRECTORY), "index.xhtml", PAGE);
    /* Removed or never made: not written down. */
    add(web, "e", NOTHING);
    /* A directory that gives way to a file. */
    dir = add(web, "f", DIRECTORY);
    dir->doubtful = true;
    dir->next = COPY;
    dir->next_stamp = node->have_stamp;
    add(dir, "x", COPY)->doubtful = true;
    /* A file that gives way to a directory. */
    dir = add(web, "g", COPY);
    dir->doubtful = true;
    dir->next = DIRECTORY;
    dir->next_stamp.ino = 99;
    node = add(dir, "y", NOTHING);
    node->next = DIRECTORY;
    node->doubtful = true;
    add(web, "h", COPY);
    s->trees[KIND_GOPHER] = node_new(NULL, "", 0);
    s->trees[KIND_GOPHER]->have = DIRECTORY;
}

static void test_state_round_trip(void)
{
    struct state s, back;
    struct buf text = {0}, again = {0};
    struct node *web;

    make_sample(&s);
    state_write(&s, &text);
    CHECK_TEXT(text.data,
               "staticpagegen-state 1\n"
               "unfinished 0123456789abcdef0123456789abcdef\n"
               "tree web\n"
               "f b r 7,5,-3.999999999,1700000000.0 7,5,-3.999999999,1700000000.0 %0A%20%FF%25\n"
               "d d\n"
               "d deep\n"
               "p 7,5,-3.999999999,1700000000.0 index.xhtml\n"
               "u\n"
               "u\n"
               "?d 10 f\n"
               "?f 7,5,-3.999999999,1700000000.0 x\n"
               "u\n"
               "?f 7,5,-3.999999999,1700000000.0 f\n"
               "?f 11,5,-3.999999999,1700000000.0 g\n"
               "?d 99 g\n"
               "?d 0 y\n"
               "u\n"
               "u\n"
               "f t s 12,5,-3.999999999,1700000000.0 - h\n"
               "tree gopher\n"
               "end 20 3db60f32\n");
    if (state_parse(&back, text.data, text.len) != NULL) {
        CHECK(!"the state can be read again");
    } else {
        state_write(&back, &again);
        CHECK_TEXT(buf_text(&again), text.data);
        web = back.trees[KIND_WEB];
        CHECK(web->child_count == 5);
        CHECK_TEXT(web->children[0]->name, "\n \xFF%");
        CHECK(same_stamp(&web->children[0]->have_stamp, &s.trees[KIND_WEB]->children[0]->have_stamp));
        CHECK(web->children[2]->have == DIRECTORY && web->children[2]->next == COPY);
        CHECK(web->children[3]->have == COPY && web->children[3]->next == DIRECTORY);
        CHECK(!web->children[4]->source_known);
    }
    state_free(&back);
    state_free(&s);
    buf_free(&text);
    buf_free(&again);
}

/* Adds the right last line, so that only the content decides. */
static const char *parse_lines(const char *lines)
{
    struct state s;
    struct buf text = {0}, end = {0};
    const char *reason;
    unsigned long long count = 1;
    size_t i;

    buf_str(&text, "staticpagegen-state 1\n");
    buf_str(&text, lines);
    for (i = 0; lines[i] != '\0'; i++)
        count += lines[i] == '\n';
    buf_str(&end, "end ");
    buf_unum(&end, count);
    {
        char sum[16];

        snprintf(sum, sizeof sum, " %08lx\n", (unsigned long)text_checksum(text.data, text.len));
        buf_str(&end, sum);
    }
    buf_add(&text, end.data, end.len);
    reason = state_parse(&s, text.data, text.len);
    if (reason != NULL)
        CHECK(s.trees[KIND_WEB] == NULL && s.trees[KIND_GOPHER] == NULL && s.token[0] == '\0');
    state_free(&s);
    buf_free(&text);
    buf_free(&end);
    return reason;
}

static void test_hostile_state(void)
{
    static const char *const good[] = {
        "", "tree web\n", "tree gopher\n", "tree web\nd a\nu\ntree gopher\nd a\nu\n",
        "tree web\nd ...\nu\n", "tree web\np 1,2,3.4,5.6 a\n", "unfinished 0123456789abcdef0123456789abcdef\n",
        "tree web\n?f 1,2,3.4,5.6 a\n?f 2,2,3.4,5.6 a\n", "tree web\nd %2A\nu\n"};
    static const char *const bad[] = {
        /* names that would lead somewhere else */
        "tree web\nd ..\nu\n", "tree web\nd .\nu\n", "tree web\np 1,2,3.4,5.6 ..\n", "tree web\nd %2E%2E\nu\n",
        "tree web\nd a%2Fb\nu\n", "tree web\nd %2Fetc\nu\n", "tree web\nd /etc\nu\n", "tree web\nd ../x\nu\n",
        "tree web\nd a%00b\nu\n", "tree web\n?d 1 ..\nu\n", "tree web\nd \nu\n",
        /* structure */
        "u\n", "d a\nu\n", "tree web\nu\n", "tree web\nd a\n", "tree web\ntree web\n", "tree web\nd a\ntree gopher\nu\n",
        "tree other\n", "tree\n", "tree web x\n", "\n", " \n", "tree web\n\n", "tree web\nx a\n",
        "tree web\nd b\nu\nd a\nu\n", "tree web\nd a\nu\nd a\nu\n", "tree web\n?d 1 a\nu\n?d 2 a\nu\n",
        "tree web\n?f 1,2,3.4,5.6 a\n?f 2,2,3.4,5.6 a\n?f 3,2,3.4,5.6 a\n", "tree web\nd a\nu\n?f 1,2,3.4,5.6 a\n",
        "unfinished 0123456789abcdef0123456789abcde\n", "unfinished 0123456789abcdef0123456789abcdeF\n",
        "unfinished ../../../../../../../../../../../\n", "tree web\nunfinished 0123456789abcdef0123456789abcdef\n",
        /* numbers */
        "tree web\np 1,2,3.4 a\n", "tree web\np 1,2,3.4,5.6,7 a\n", "tree web\np -1,2,3.4,5.6 a\n",
        "tree web\np 1,-2,3.4,5.6 a\n", "tree web\np 1,2,3.1000000000,5.6 a\n", "tree web\np 1,2,-0.4,5.6 a\n",
        "tree web\np 18446744073709551616,2,3.4,5.6 a\n", "tree web\np 1,9223372036854775808,3.4,5.6 a\n",
        "tree web\np 1,2,9223372036854775808.4,5.6 a\n", "tree web\np 01,2,3.4,5.6 a\n", "tree web\np 1,2,3,5 a\n",
        "tree web\n?d x a\nu\n", "tree web\n?d 1,2 a\nu\n", "tree web\n?x 1 a\n",
        "tree web\nf x s 1,2,3.4,5.6 - a\n", "tree web\nf t x 1,2,3.4,5.6 - a\n", "tree web\nf t s 1,2,3.4,5.6 x a\n",
        "tree web\nf t s - - a\n"};
    struct state s;
    size_t i;

    for (i = 0; i < sizeof good / sizeof good[0]; i++)
        check(parse_lines(good[i]) == NULL, good[i], __LINE__);
    for (i = 0; i < sizeof bad / sizeof bad[0]; i++)
        check(parse_lines(bad[i]) != NULL, bad[i], __LINE__);

    CHECK_TEXT(state_parse(&s, "", 0), "it is damaged");
    CHECK_TEXT(state_parse(&s, "x", 1), "it is damaged");
    CHECK_TEXT(state_parse(&s, "staticpagegen-state 1\n", 22), "it is damaged");
    CHECK_TEXT(state_parse(&s, "staticpagegen-state 1", 21), "it is damaged");
    CHECK_TEXT(state_parse(&s, "staticpagegen-state 2\nend 1 00000000\n", 37), "its version is not known");
}

/* A single wrong byte or a missing end is always noticed. */
static void test_damaged_state(void)
{
    struct state s, back;
    struct buf text = {0};
    size_t i;
    int round;

    make_sample(&s);
    state_write(&s, &text);
    state_free(&s);
    for (i = 0; i < text.len; i++)
        if (state_parse(&back, text.data, i) == NULL)
            CHECK(!"a state that was cut off is rejected");
    for (i = 0; i < text.len; i++) {
        const char saved = text.data[i];

        text.data[i] = (char)(saved ^ (1 << random_below(8)));
        if (state_parse(&back, text.data, text.len) == NULL)
            CHECK(!"a state with a wrong bit is rejected");
        text.data[i] = saved;
    }
    buf_free(&text);

    /* Random lines with a right checksum reach the code behind it. */
    for (round = 0; round < 20000; round++) {
        static const char *const pieces[] = {"tree web\n", "tree gopher\n", "d a\n", "d b\n", "u\n", "?d 1 c\n",
                                             "?f 1,2,3.4,5.6 c\n", "?p 1,2,3.4,5.6 d\n", "p 1,2,3.4,5.6 e\n",
                                             "f t s 1,2,3.4,5.6 - f\n", "f b r 1,2,3.4,5.6 7,8,9.1,2.3 g\n", "%", " ", "d .."};
        uint32_t left = random_below(14);

        buf_str(&text, random_below(4) == 0 ? "" : "tree web\n");
        while (left-- > 0) {
            const uint32_t choice = random_below(40);

            buf_str(&text, pieces[choice < 14 ? choice : choice % 11]);
        }
        parse_lines(buf_text(&text));
        buf_clear(&text);
    }
    buf_free(&text);
}

/* ---- Running out of memory ---- */

static void write_file(const char *path, const char *text)
{
    FILE *f = fopen(path, "w");

    if (f == NULL || fputs(text, f) == EOF || fclose(f) != 0) {
        perror(path);
        exit(2);
    }
}

static bool run_command(const char *command)
{
    const int status = system(command);

    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}

static struct settings sample_settings(void)
{
    struct settings settings;

    memset(&settings, 0, sizeof settings);
    settings.source = "in";
    settings.output = "out";
    settings.make[KIND_WEB] = true;
    settings.make[KIND_GOPHER] = true;
    settings.title = "Title";
    settings.host = "server";
    settings.port = "port";
    return settings;
}

/* Runs publish() in a process of its own. Returns its exit code or -1. */
static int publish_apart(const struct settings *settings, unsigned long fail_after)
{
    int status;
    pid_t child;

    fflush(NULL);
    child = fork();
    if (child == 0) {
        FILE *quiet = fopen("/dev/null", "w");
        int code;

        if (freopen("/dev/null", "w", stderr) == NULL)
            _exit(3);
        mem_fail_after(fail_after);
        code = publish(settings, quiet);
        _exit(code);
    }
    if (child < 0 || waitpid(child, &status, 0) != child)
        return -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

/* Goes into a new directory for temporary files, whose name is put into `dir`. With `in_memory` that is in a file
 * system in memory if there is one, so that a test with many runs does not have to wait for a disk. */
static void enter_temporary_dir(struct buf *dir, bool in_memory)
{
    const char *parent = in_memory && access("/dev/shm", W_OK | X_OK) == 0 ? "/dev/shm" : getenv("TMPDIR");

    buf_str(dir, parent != NULL && *parent != '\0' ? parent : "/tmp");
    buf_str(dir, "/staticpagegen-unit-XXXXXX");
    if (mkdtemp(dir->data) == NULL || chdir(dir->data) != 0) {
        perror(dir->data);
        exit(2);
    }
}

/* The directory has to be empty again. */
static void leave_temporary_dir(struct buf *dir)
{
    CHECK(chdir("/") == 0 && rmdir(dir->data) == 0);
    buf_free(dir);
}

static enum target_kind follow(const char *name, bool allow_outside)
{
    struct link_rules rules;
    struct target target;
    struct stat st;
    enum target_kind kind;
    const int dir = dir_open(AT_FDCWD, "in", false);

    memset(&rules, 0, sizeof rules);
    CHECK(dir >= 0 && fstat(dir, &st) == 0);
    rules.inside = identity_of(&st);
    rules.allow_outside = allow_outside;
    CHECK(stat("in/hidden", &st) == 0);
    rules.hidden[rules.hidden_count++] = identity_of(&st);
    kind = link_follow(dir, name, &rules, &target);
    target_free(&target);
    file_close(dir);
    return kind;
}

static void test_files(void)
{
    struct buf dir = {0}, text = {0};
    int fd;

    enter_temporary_dir(&dir, false);
    CHECK(run_command("mkdir -p in/sub/deep in/hidden/x outside/y && echo one > in/file && echo two > outside/file && "
                      "ln -s sub in/to-sub && ln -s ../outside in/out && ln -s ../outside/file in/out-file && "
                      "ln -s ../in/sub/../file in/round && ln -s nowhere in/lost && ln -s self in/self && "
                      "ln -s file/ in/no-dir && ln -s hidden/x in/below-hidden && mkfifo in/fifo && ln -s fifo in/to-fifo"));

    /* What was checked a moment ago can be a link by now, so opening must not follow it. */
    CHECK(dir_open(AT_FDCWD, "in/to-sub", false) < 0);
    fd = dir_open(AT_FDCWD, "in/to-sub", true);
    CHECK(fd >= 0);
    file_close(fd);

    CHECK(follow("to-sub", false) == TARGET_DIR);
    CHECK(follow("round", false) == TARGET_FILE);
    CHECK(follow("out", false) == TARGET_OUTSIDE);
    CHECK(follow("out-file", false) == TARGET_OUTSIDE);
    CHECK(follow("out", true) == TARGET_DIR);
    CHECK(follow("out-file", true) == TARGET_FILE);
    CHECK(follow("lost", false) == TARGET_MISSING);
    CHECK(follow("no-dir", false) == TARGET_MISSING);
    CHECK(follow("self", false) == TARGET_LOOP);
    CHECK(follow("below-hidden", false) == TARGET_HIDDEN);
    CHECK(follow("to-fifo", false) == TARGET_SPECIAL);

    /* As many links in a row as the system itself follows, and one more. */
    CHECK(run_command("ln -s file in/chain1 && i=1 && while [ $i -lt 41 ]; do "
                      "ln -s chain$i in/chain$((i + 1)) || exit 1; i=$((i + 1)); done"));
    CHECK(follow("chain40", false) == TARGET_FILE);
    CHECK(follow("chain41", false) == TARGET_LOOP);

    /* Files are never removed together with a directory. */
    CHECK(run_command("mkdir -p hollow/a/b hollow/a/c hollow/d full/a/b && echo keep > full/a/b/file"));
    CHECK(dir_remove_hollow(AT_FDCWD, "hollow"));
    CHECK(access("hollow", F_OK) != 0);
    CHECK(dir_remove_hollow(AT_FDCWD, "hollow")); /* it is gone, and that is what was asked for */
    CHECK(!dir_remove_hollow(AT_FDCWD, "full"));
    CHECK(!dir_remove_hollow(AT_FDCWD, "in/file"));
    CHECK(run_command("test -f full/a/b/file"));

    /* Reading ends soon after a NUL byte, whatever size the file claims to have. */
    fd = open("holes", O_RDWR | O_CREAT, 0600);
    CHECK(fd >= 0 && ftruncate(fd, (off_t)1 << 40) == 0 && file_read_text(fd, &text) && text.len < 1000000);
    file_close(fd);
    buf_free(&text);

    CHECK(run_command("rm -rf in outside full holes"));
    leave_temporary_dir(&dir);
}

/* Another directory takes the place of one that has been read. Nothing in it may be opened. */
static void test_exchanged_source(void)
{
    struct buf dir = {0};
    struct report report;
    struct source source;
    struct stat st;
    int fd, open_dir;

    enter_temporary_dir(&dir, false);
    CHECK(run_command("mkdir -p in/d other && echo one > in/d/file && echo secret > other/file && ln -s d in/link"));
    memset(&report, 0, sizeof report);
    memset(&source, 0, sizeof source);
    report.out = stderr;
    source.path = "in";
    source.report = &report;
    open_dir = dir_open(AT_FDCWD, "in", false);
    source_read(&source, open_dir);
    source_free(&source);
    /* An interrupted program does not read on. */
    files_interrupted = 1;
    source_read(&source, open_dir);
    CHECK(source.root->child_count == 0);
    source_free(&source);
    files_interrupted = 0;
    source_read(&source, open_dir);
    CHECK(source.root->child_count == 2 && source.root->children[0]->child_count == 1 &&
          source.root->children[1]->child_count == 1);
    if (failures == 0) {
        const struct source_node *direct = source.root->children[0], *linked = source.root->children[1];

        fd = source_open(&source, direct->children[0], &st);
        CHECK(fd >= 0 && st.st_size == 4);
        file_close(fd);
        walker_forget(&source.walker, direct);
        walker_forget(&source.walker, linked);
        CHECK(run_command("mv in/d old && mv other in/d"));
        CHECK(source_open(&source, direct->children[0], &st) < 0 && errno == ESTALE);
        CHECK(source_open(&source, linked->children[0], &st) < 0 && errno == ESTALE);
        CHECK(run_command("mv in/d other && ln -s ../other in/d"));
        CHECK(source_open(&source, direct->children[0], &st) < 0);
        CHECK(source_open(&source, linked->children[0], &st) < 0);
        /* The name of a file itself can become something that is not a file. */
        CHECK(run_command("rm in/d old/file && mv old in/d && mkfifo in/d/file"));
        CHECK(source_open(&source, direct->children[0], &st) < 0 && errno == ESTALE);
    }
    source_free(&source);
    file_close(open_dir);
    CHECK(run_command("rm -rf in other old"));
    leave_temporary_dir(&dir);
}

/* Memory may run out at any allocation. Afterwards a normal run has to give the same output as always. */
static void test_out_of_memory(void)
{
    const struct settings settings = sample_settings();
    struct buf dir = {0};
    unsigned long limit = 1, tried = 0;
    int code = 1;

    enter_temporary_dir(&dir, true);
    CHECK(run_command("mkdir -p in/a/b in/c"));
    write_file("in/a/one.txt", "one\n");
    write_file("in/a/b/two", "two\n");
    write_file("in/c/three", "three\n");
    CHECK(publish_apart(&settings, 0) == 0);
    CHECK(run_command("mv out expected && mkdir out && cp -R in in.old"));

    /* The first run, and then an update in which a file becomes a directory and the other way round. */
    for (; code == 1; limit += 1 + limit / 10, tried++) {
        CHECK(run_command("rm -rf out in && cp -R in.old in"));
        code = publish_apart(&settings, limit);
        CHECK(code == 0 || code == 1);
        CHECK(run_command("test -z \"$(find out -name '.staticpagegen-*' 2>/dev/null)\" && test ! -e out/.staticpagegen.state.new"));
        CHECK(publish_apart(&settings, 0) == 0);
        CHECK(run_command("diff -r expected/xhtml out/xhtml && diff -r expected/gopher out/gopher"));
    }
    CHECK(code == 0 && tried > 30);
    CHECK(run_command("rm -r in/a/b in/c/three && mkdir -p in/c/three/x && cp in/a/one.txt in/a/b && "
                      "mkdir changed && cp -R in changed.in"));
    {
        struct settings other = settings;

        other.output = "changed";
        CHECK(publish_apart(&other, 0) == 0);
    }
    for (limit = 1, code = 1; code == 1; limit += 1 + limit / 10) {
        CHECK(run_command("rm -rf out in && cp -R in.old in"));
        CHECK(publish_apart(&settings, 0) == 0);
        CHECK(run_command("rm -rf in && cp -R changed.in in"));
        code = publish_apart(&settings, limit);
        CHECK(code == 0 || code == 1);
        CHECK(publish_apart(&settings, 0) == 0);
        CHECK(run_command("diff -r changed/xhtml out/xhtml && diff -r changed/gopher out/gopher"));
    }
    CHECK(code == 0);
    CHECK(run_command("rm -rf in in.old changed.in out expected changed"));
    leave_temporary_dir(&dir);
}

/* Sizes that do not fit end the program with a message instead of wrapping around. */
static void test_size_overflow(void)
{
    int variant;

    for (variant = 0; variant < 3; variant++) {
        int status = 0;
        pid_t child;

        fflush(NULL);
        child = fork();
        if (child == 0) {
            struct buf b = {0};

            if (freopen("/dev/null", "w", stderr) == NULL)
                _exit(3);
            if (variant == 0)
                mem_resize(NULL, SIZE_MAX / 2, 3);
            else if (variant == 1)
                mem_sum(SIZE_MAX, 1);
            else
                buf_reserve(&b, SIZE_MAX);
            _exit(0);
        }
        CHECK(waitpid(child, &status, 0) == child && WIFEXITED(status) && WEXITSTATUS(status) == 1);
    }
}

int main(void)
{
    test_escaping();
    test_url_round_trip();
    test_kinds_of_files();
    test_small_things();
    test_placeholders();
    test_template_layout();
    test_template_errors();
    test_template_noise();
    test_state_round_trip();
    test_hostile_state();
    test_damaged_state();
    test_size_overflow();
    test_files();
    test_exchanged_source();
    test_out_of_memory();
    printf("%lu checks, %lu failed\n", checks, failures);
    return failures > 0;
}
