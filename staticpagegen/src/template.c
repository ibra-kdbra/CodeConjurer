#include "platform.h"

#include "template.h"
#include "text.h"

#include <stdlib.h>
#include <string.h>

static const char builtin_web[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<!DOCTYPE html PUBLIC \"-//W3C//DTD XHTML Basic 1.0//EN\" \"http://www.w3.org/TR/xhtml-basic/xhtml-basic10.dtd\">\n"
    "<html xmlns=\"http://www.w3.org/1999/xhtml\" xml:lang=\"en\">\n"
    "<head>\n"
    "<title>{{title}}</title>\n"
    "<meta name=\"generator\" content=\"{{generator}}\" />\n"
    "</head>\n"
    "<body>\n"
    "<h1><a href=\"{{root_url}}\">{{title}}</a></h1>\n"
    "<p>{{path}}</p>\n"
    "{{#parent}}\n"
    "<p><a href=\"{{parent_url}}\">../</a></p>\n"
    "{{/parent}}\n"
    "{{#has_entries}}\n"
    "<ul>\n"
    "{{#entries}}\n"
    "<li><a href=\"{{url}}\">{{name}}{{#is_dir}}/{{/is_dir}}</a></li>\n"
    "{{/entries}}\n"
    "</ul>\n"
    "{{/has_entries}}\n"
    "</body>\n"
    "</html>\n";

static const char builtin_gopher[] =
    "[1|{{title}}|{{root_url}}|{{host}}|{{port}}]\n"
    "{{#parent}}\n"
    "[1|../|{{parent_url}}|{{host}}|{{port}}]\n"
    "{{/parent}}\n"
    "{{#dirs}}\n"
    "[1|{{name}}/|{{url}}|{{host}}|{{port}}]\n"
    "{{/dirs}}\n"
    "{{#files}}\n"
    "[{{type}}|{{name}}|{{url}}|{{host}}|{{port}}]\n"
    "{{/files}}\n";

const char *template_builtin(enum kind kind)
{
    return kind == KIND_WEB ? builtin_web : builtin_gopher;
}

const char *page_file_name(enum kind kind)
{
    return kind == KIND_WEB ? "index.xhtml" : "index.gph";
}

enum field {
    F_TITLE, F_PATH, F_ROOT_URL, F_GENERATOR, F_DIR_COUNT, F_FILE_COUNT, F_PARENT_URL, F_HOST, F_PORT,
    F_NAME, F_URL, F_SIZE, F_MODIFIED, F_TYPE,
    F_PARENT, F_HAS_ENTRIES, F_HAS_DIRS, F_HAS_FILES, F_IS_DIR,
    F_ENTRIES, F_DIRS, F_FILES
};

enum shape { VALUE, CONDITION, LIST };

static const struct {
    const char *name;
    enum field field;
    enum shape shape;
    bool in_list;     /* describes one entry, so it needs a list around it */
    bool gopher_only;
} fields[] = {
    {"title", F_TITLE, VALUE, false, false},
    {"path", F_PATH, VALUE, false, false},
    {"root_url", F_ROOT_URL, VALUE, false, false},
    {"generator", F_GENERATOR, VALUE, false, false},
    {"dir_count", F_DIR_COUNT, VALUE, false, false},
    {"file_count", F_FILE_COUNT, VALUE, false, false},
    {"parent_url", F_PARENT_URL, VALUE, false, false},
    {"host", F_HOST, VALUE, false, true},
    {"port", F_PORT, VALUE, false, true},
    {"name", F_NAME, VALUE, true, false},
    {"url", F_URL, VALUE, true, false},
    {"size", F_SIZE, VALUE, true, false},
    {"modified", F_MODIFIED, VALUE, true, false},
    {"type", F_TYPE, VALUE, true, true},
    {"parent", F_PARENT, CONDITION, false, false},
    {"has_entries", F_HAS_ENTRIES, CONDITION, false, false},
    {"has_dirs", F_HAS_DIRS, CONDITION, false, false},
    {"has_files", F_HAS_FILES, CONDITION, false, false},
    {"is_dir", F_IS_DIR, CONDITION, true, false},
    {"entries", F_ENTRIES, LIST, false, false},
    {"dirs", F_DIRS, LIST, false, false},
    {"files", F_FILES, LIST, false, false},
};

enum step_kind { STEP_TEXT, STEP_VALUE, STEP_REPEAT, STEP_IF, STEP_IF_NOT, STEP_END };

struct step {
    enum step_kind kind;
    enum field field;
    size_t at;     /* STEP_TEXT: offset in the text; section: index of its STEP_END; STEP_END: index of its start */
    size_t length; /* STEP_TEXT only */
};

struct template {
    enum kind kind;
    char *text;
    struct step *steps;
    size_t count, capacity;
};

struct parser {
    struct template *t;
    size_t length;
    struct template_error *error;
    struct {
        size_t step;
        size_t name;   /* index in `fields` */
        size_t offset; /* of the opening tag */
    } open[TEMPLATE_MAX_DEPTH];
    size_t depth;
};

static void find_position(const char *text, size_t offset, size_t *line, size_t *column)
{
    size_t i, start = 0;

    *line = 1;
    for (i = 0; i < offset; i++) {
        if (text[i] == '\n') {
            ++*line;
            start = i + 1;
        }
    }
    *column = offset - start + 1;
}

/* Rejects the template. The reason is put together from three parts; the middle one is shown quoted. */
static bool reject(struct parser *p, size_t offset, const char *before, const char *name, size_t length,
                   const char *after)
{
    struct buf *reason = &p->error->reason;

    find_position(p->t->text, offset, &p->error->line, &p->error->column);
    buf_clear(reason);
    buf_str(reason, before);
    if (name != NULL) {
        /* A forgotten brace can make the rest of the file one long tag. */
        const size_t shown = length > 40 ? 40 : length;

        buf_byte(reason, '"');
        text_add_visible(reason, name, shown);
        buf_str(reason, shown < length ? "...\"" : "\"");
    }
    buf_str(reason, after);
    return false;
}

static size_t add_step(struct template *t, enum step_kind kind, enum field field, size_t at, size_t length)
{
    struct step *step;

    t->steps = mem_grow(t->steps, t->count, &t->capacity, sizeof *t->steps);
    step = &t->steps[t->count];
    step->kind = kind;
    step->field = field;
    step->at = at;
    step->length = length;
    return t->count++;
}

static void add_text(struct template *t, size_t from, size_t to)
{
    if (to > from)
        add_step(t, STEP_TEXT, F_TITLE, from, to - from);
}

static bool is_blank(char c)
{
    return c == ' ' || c == '\t';
}

static bool is_space(char c)
{
    return is_blank(c) || c == '\n' || c == '\r';
}

/* Finds two equal characters in a row. Returns `length` if there are none. */
static size_t find_pair(const char *text, size_t from, size_t length, char c)
{
    while (from + 1 < length) {
        const char *hit = memchr(text + from, c, length - from - 1);

        if (hit == NULL)
            break;
        from = (size_t)(hit - text);
        if (text[from + 1] == c)
            return from;
        from++;
    }
    return length;
}

static bool in_list(const struct parser *p)
{
    size_t i;

    for (i = 0; i < p->depth; i++)
        if (p->t->steps[p->open[i].step].kind == STEP_REPEAT)
            return true;
    return false;
}

static bool look_up(struct parser *p, size_t offset, const char *name, size_t length, size_t *index)
{
    size_t i;

    if (length == 0)
        return reject(p, offset, "the tag has no name", NULL, 0, "");
    for (i = 0; i < length; i++) {
        const char c = name[i];

        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'))
            return reject(p, offset, "", name, length, " is not a name; names consist of a-z, 0-9 and _");
    }
    for (i = 0; i < sizeof fields / sizeof fields[0]; i++) {
        if (strlen(fields[i].name) != length || memcmp(fields[i].name, name, length) != 0)
            continue;
        if (fields[i].gopher_only && p->t->kind != KIND_GOPHER)
            return reject(p, offset, "", name, length, " exists only in Gopher templates");
        if (fields[i].in_list && !in_list(p))
            return reject(p, offset, "", name, length, " can only be used inside of entries, dirs or files");
        *index = i;
        return true;
    }
    return reject(p, offset, "unknown placeholder ", name, length, "");
}

static bool open_section(struct parser *p, size_t offset, const char *name, size_t length, bool inverted)
{
    enum step_kind kind;
    size_t index;

    if (!look_up(p, offset, name, length, &index))
        return false;
    if (fields[index].shape == VALUE)
        return reject(p, offset, "", name, length, " is a value and cannot be used as a section");
    if (inverted)
        kind = STEP_IF_NOT;
    else
        kind = fields[index].shape == LIST ? STEP_REPEAT : STEP_IF;
    if (kind == STEP_REPEAT && in_list(p))
        return reject(p, offset, "the list ", name, length, " is inside of another list");
    if (p->depth == TEMPLATE_MAX_DEPTH)
        return reject(p, offset, "the section ", name, length, " is nested too deeply");
    p->open[p->depth].name = index;
    p->open[p->depth].offset = offset;
    p->open[p->depth].step = add_step(p->t, kind, fields[index].field, 0, 0);
    p->depth++;
    return true;
}

static bool close_section(struct parser *p, size_t offset, const char *name, size_t length)
{
    const char *expected;
    size_t start, end;

    if (p->depth == 0)
        return reject(p, offset, "the section ", name, length, " is closed but was not opened");
    expected = fields[p->open[p->depth - 1].name].name;
    if (strlen(expected) != length || memcmp(expected, name, length) != 0) {
        size_t line, column;
        struct buf after = {0};

        find_position(p->t->text, p->open[p->depth - 1].offset, &line, &column);
        buf_str(&after, " is closed here, but \"");
        buf_str(&after, expected);
        buf_str(&after, "\" from line ");
        buf_unum(&after, line);
        buf_str(&after, ", column ");
        buf_unum(&after, column);
        buf_str(&after, " is still open");
        reject(p, offset, "the section ", name, length, buf_text(&after));
        buf_free(&after);
        return false;
    }
    p->depth--;
    start = p->open[p->depth].step;
    end = add_step(p->t, STEP_END, p->t->steps[start].field, start, 0);
    p->t->steps[start].at = end;
    return true;
}

static bool parse(struct parser *p)
{
    const char *text = p->t->text;
    const char *nul = memchr(text, '\0', p->length);
    size_t at = 0;

    if (nul != NULL)
        return reject(p, (size_t)(nul - text), "the template contains a NUL byte", NULL, 0, "");
    while (at < p->length) {
        const size_t tag = find_pair(text, at, p->length, '{');
        size_t end, from, to, next, text_end;
        char sign = '\0';
        size_t index;

        if (tag == p->length) {
            add_text(p->t, at, p->length);
            break;
        }
        end = find_pair(text, tag + 2, p->length, '}');
        if (end == p->length)
            return reject(p, tag, "the tag is not closed; }} is missing", NULL, 0, "");
        from = tag + 2;
        to = end;
        next = end + 2;
        text_end = tag;
        while (from < to && is_space(text[from]))
            from++;
        while (to > from && is_space(text[to - 1]))
            to--;
        if (from < to && strchr("#^/!", text[from]) != NULL) {
            size_t line_start = tag, line_end = next;

            sign = text[from++];
            while (from < to && is_space(text[from]))
                from++;
            /* A tag that is alone on its line takes the whole line with it. */
            while (line_start > at && is_blank(text[line_start - 1]))
                line_start--;
            while (line_end < p->length && is_blank(text[line_end]))
                line_end++;
            if (line_end + 1 < p->length && text[line_end] == '\r' && text[line_end + 1] == '\n')
                line_end++;
            if ((line_start == 0 || text[line_start - 1] == '\n') &&
                (line_end == p->length || text[line_end] == '\n')) {
                text_end = line_start;
                next = line_end < p->length ? line_end + 1 : line_end;
            }
        }
        add_text(p->t, at, text_end);
        if (sign == '#' || sign == '^') {
            if (!open_section(p, tag, text + from, to - from, sign == '^'))
                return false;
        } else if (sign == '/') {
            if (!close_section(p, tag, text + from, to - from))
                return false;
        } else if (sign == '\0') {
            if (!look_up(p, tag, text + from, to - from, &index))
                return false;
            if (fields[index].shape != VALUE)
                return reject(p, tag, "", text + from, to - from, " is not a value; use it as a section");
            add_step(p->t, STEP_VALUE, fields[index].field, 0, 0);
        }
        at = next;
    }
    if (p->depth > 0) {
        const char *name = fields[p->open[p->depth - 1].name].name;

        return reject(p, p->open[p->depth - 1].offset, "the section ", name, strlen(name), " is not closed");
    }
    return true;
}

struct template *template_parse(enum kind kind, const char *text, size_t length, struct template_error *error)
{
    struct template *t = mem_new(sizeof *t);
    struct parser *p = mem_new(sizeof *p);
    bool valid;

    t->kind = kind;
    t->text = mem_copy(text, length);
    p->t = t;
    p->length = length;
    p->error = error;
    valid = parse(p);
    free(p);
    if (valid)
        return t;
    template_free(t);
    return NULL;
}

void template_free(struct template *t)
{
    if (t == NULL)
        return;
    free(t->text);
    free(t->steps);
    free(t);
}

static size_t count_levels(const char *path)
{
    size_t levels = 0;

    for (path++; *path != '\0'; path++)
        if (*path == '/')
            levels++;
    return levels;
}

/* Directory above `path`. If a menu cannot name it, the nearest one above that a menu can name. */
static size_t parent_length(const char *path)
{
    size_t length = strlen(path);

    do {
        length--;
        while (length > 0 && path[length - 1] != '/')
            length--;
    } while (length > 1 && !text_fits_menu(path, length));
    return length;
}

static void add_web_value(enum field field, const struct page *page, const struct page_entry *entry, struct buf *out)
{
    size_t levels;

    switch (field) {
    case F_ROOT_URL:
        for (levels = count_levels(page->path); levels > 0; levels--)
            buf_str(out, "../");
        buf_str(out, page_file_name(KIND_WEB));
        break;
    case F_PARENT_URL:
        if (page->path[1] != '\0') {
            buf_str(out, "../");
            buf_str(out, page_file_name(KIND_WEB));
        }
        break;
    case F_URL:
        text_add_url(out, entry->name, strlen(entry->name));
        if (entry->is_dir) {
            buf_byte(out, '/');
            buf_str(out, page_file_name(KIND_WEB));
        }
        break;
    default:
        break;
    }
}

static void add_gopher_value(enum field field, const struct page *page, const struct page_entry *entry,
                             struct buf *out)
{
    switch (field) {
    case F_ROOT_URL:
        buf_byte(out, '/');
        break;
    case F_PARENT_URL:
        if (page->path[1] != '\0')
            text_add_menu(out, page->path, parent_length(page->path));
        break;
    case F_URL:
        text_add_menu(out, page->path, strlen(page->path));
        text_add_menu(out, entry->name, strlen(entry->name));
        if (entry->is_dir)
            buf_byte(out, '/');
        break;
    case F_HOST:
        text_add_menu(out, page->host, strlen(page->host));
        break;
    case F_PORT:
        text_add_menu(out, page->port, strlen(page->port));
        break;
    case F_TYPE:
        buf_byte(out, entry->is_dir ? '1' : entry->type);
        break;
    default:
        break;
    }
}

static void add_value(enum kind kind, enum field field, const struct page *page, const struct page_entry *entry,
                      struct buf *out)
{
    void (*const add_escaped)(struct buf *, const char *, size_t) = kind == KIND_WEB ? text_add_xml : text_add_menu;

    switch (field) {
    case F_TITLE:
        add_escaped(out, page->title, strlen(page->title));
        break;
    case F_PATH:
        add_escaped(out, page->path, strlen(page->path));
        break;
    case F_GENERATOR:
        buf_str(out, PROGRAM_NAME " " PROGRAM_VERSION);
        break;
    case F_DIR_COUNT:
        buf_unum(out, page->dir_count);
        break;
    case F_FILE_COUNT:
        buf_unum(out, page->file_count);
        break;
    case F_NAME:
        add_escaped(out, entry->name, strlen(entry->name));
        break;
    case F_SIZE:
        if (!entry->is_dir)
            buf_unum(out, entry->size);
        break;
    case F_MODIFIED:
        text_add_time(out, entry->modified);
        break;
    default:
        if (kind == KIND_WEB)
            add_web_value(field, page, entry, out);
        else
            add_gopher_value(field, page, entry, out);
        break;
    }
}

static bool is_true(enum field field, const struct page *page, const struct page_entry *entry)
{
    switch (field) {
    case F_PARENT:
        return page->path[1] != '\0';
    case F_IS_DIR:
        return entry->is_dir;
    case F_DIRS:
    case F_HAS_DIRS:
        return page->dir_count > 0;
    case F_FILES:
    case F_HAS_FILES:
        return page->file_count > 0;
    default:
        return page->dir_count + page->file_count > 0;
    }
}

void template_render(const struct template *t, const struct page *page, struct buf *out)
{
    const struct page_entry *entry = NULL, *end = NULL;
    bool ends_in_backslash = false;
    size_t i;

    for (i = 0; i < t->count; i++) {
        const struct step *step = &t->steps[i];
        size_t before = out->len;

        switch (step->kind) {
        case STEP_TEXT:
            /* In a menu a backslash would take away the meaning of the separator behind it. */
            if (ends_in_backslash && t->text[step->at] == '|')
                buf_byte(out, ' ');
            ends_in_backslash = false;
            buf_add(out, t->text + step->at, step->length);
            break;
        case STEP_VALUE:
            add_value(t->kind, step->field, page, entry, out);
            if (out->len > before)
                ends_in_backslash = t->kind == KIND_GOPHER && out->data[out->len - 1] == '\\';
            break;
        case STEP_REPEAT:
            if (!is_true(step->field, page, entry)) {
                i = step->at;
                break;
            }
            entry = page->entries + (step->field == F_FILES ? page->dir_count : 0);
            end = page->entries + page->dir_count + (step->field == F_DIRS ? 0 : page->file_count);
            break;
        case STEP_IF:
            if (!is_true(step->field, page, entry))
                i = step->at;
            break;
        case STEP_IF_NOT:
            if (is_true(step->field, page, entry))
                i = step->at;
            break;
        case STEP_END:
            if (t->steps[step->at].kind == STEP_REPEAT && ++entry < end)
                i = step->at;
            break;
        }
    }
}
