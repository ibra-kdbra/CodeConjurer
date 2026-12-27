#include "screen.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void fault(struct screen *screen, const char *what)
{
    if (screen->faults++ == 0)
        (void)snprintf(screen->first_fault, sizeof screen->first_fault, "%s (\"%.*s\")", what,
                       (int)(screen->sequence_size > 1 && screen->sequence[0] == '\033'
                                 ? screen->sequence_size - 1 : screen->sequence_size),
                       screen->sequence + (screen->sequence[0] == '\033'));
}

static void empty(struct screen *screen)
{
    memset(screen->places, 0, (size_t)screen->columns * (size_t)screen->rows * sizeof *screen->places);
    for (int i = 0; i < screen->columns * screen->rows; ++i)
        strcpy(screen->places[i].text, " ");
}

static void clear(struct screen *screen)
{
    screen->columns = screen->next_columns;
    screen->rows = screen->next_rows;
    free(screen->places);
    screen->places = calloc((size_t)screen->columns * (size_t)screen->rows, sizeof *screen->places);
    if (screen->places == NULL)
        abort();
    empty(screen);
    ++screen->clearings;
}

void screen_start(struct screen *screen, int columns, int rows)
{
    *screen = (struct screen){ .next_columns = columns, .next_rows = rows, .cursor_visible = true, .wraps = true };
    clear(screen);
    screen->clearings = 0;
}

void screen_free(struct screen *screen)
{
    free(screen->places);
    screen->places = NULL;
}

void screen_resize(struct screen *screen, int columns, int rows)
{
    screen->next_columns = columns;
    screen->next_rows = rows;
}

const struct place *screen_at(const struct screen *screen, int column, int row)
{
    return &screen->places[row * screen->columns + column];
}

static void put(struct screen *screen)
{
    if (!screen->other || screen->cursor_visible || screen->wraps || !screen->in_picture)
        fault(screen, "a character outside of a picture");
    if (screen->column >= screen->columns) {
        if (!screen->changing)
            fault(screen, "a character after the last column");
        return;
    }
    struct place *place = &screen->places[screen->row * screen->columns + screen->column];
    memcpy(place->text, screen->sequence, screen->sequence_size);
    place->text[screen->sequence_size] = '\0';
    strcpy(place->colour, strcmp(place->text, " ") == 0 ? "" : screen->colour);
    place->bold = screen->bold;
    ++screen->column;
}

static void set_mode(struct screen *screen, int mode, bool on)
{
    switch (mode) {
    case 7:
        screen->wraps = on;
        break;
    case 25:
        screen->cursor_visible = on;
        break;
    case 1049:
        screen->other = on;
        break;
    case 2004:
        screen->marks_pastes = on;
        break;
    case 2026:
        if (screen->in_picture && !on) {
            ++screen->pictures;
            screen->in_picture = false;
            if (screen->on_picture != NULL)
                screen->on_picture(screen, screen->data);
        }
        screen->in_picture = on;
        break;
    default:
        fault(screen, "an unknown mode");
        break;
    }
}

static void set_attributes(struct screen *screen, const char *parameters)
{
    int kind, a, b, c, used = 0;
    size_t size = strlen(parameters);

    if (strcmp(parameters, "0") == 0 || strcmp(parameters, "0;1") == 0) {
        screen->bold = size > 1;
        screen->colour[0] = '\0';
        return;
    }
    ++screen->colour_sequences;
    bool valid = (sscanf(parameters, "38;2;%d;%d;%d%n", &a, &b, &c, &used) == 3
                  && a <= 255 && b <= 255 && c <= 255)
              || (sscanf(parameters, "38;5;%d%n", &a, &used) == 1 && a <= 255)
              || (sscanf(parameters, "%d%n", &kind, &used) == 1
                  && ((kind >= 30 && kind <= 37) || (kind >= 90 && kind <= 97)));
    if (!valid || (size_t)used != size || size >= sizeof screen->colour)
        fault(screen, "an unknown attribute");
    else
        strcpy(screen->colour, parameters);
}

static void finish_sequence(struct screen *screen)
{
    char last = screen->sequence[screen->sequence_size - 1];
    char parameters[sizeof screen->sequence];
    int used = 0, a, b;

    /* without ESC [ and the last byte */
    memcpy(parameters, screen->sequence + 2, screen->sequence_size - 3);
    parameters[screen->sequence_size - 3] = '\0';

    if (last == 'h' || last == 'l') {
        if (sscanf(parameters, "?%d%n", &a, &used) != 1 || parameters[used] != '\0')
            fault(screen, "an unknown mode");
        else
            set_mode(screen, a, last == 'h');
    } else if (last == 'm') {
        set_attributes(screen, parameters);
    } else if (last == 'J' && strcmp(parameters, "2") == 0 && screen->other) {
        clear(screen);
    } else if (last == 'J' && parameters[0] == '\0' && screen->other && screen->column == 0
               && screen->row == 0) {
        empty(screen); /* everything after the cursor */
    } else if (last == 'H' && parameters[0] == '\0') {
        screen->row = screen->column = 0;
    } else if (last == 'H' && sscanf(parameters, "%d;%d%n", &a, &b, &used) == 2
               && parameters[used] == '\0') {
        bool inside = a >= 1 && a <= screen->rows && b >= 1 && b <= screen->columns;
        if (!inside && !screen->changing)
            fault(screen, "a place outside the window");
        screen->row = inside ? a - 1 : 0;
        screen->column = inside ? b - 1 : screen->columns; /* where nothing is shown */
    } else if (last == 'C') {
        a = 1;
        if (parameters[0] != '\0' && (sscanf(parameters, "%d%n", &a, &used) != 1 || parameters[used] != '\0'))
            a = 0;
        if ((a < 1 || screen->column + a >= screen->columns) && !screen->changing)
            fault(screen, "a step outside the window");
        screen->column = a < 1 || a >= screen->columns - screen->column ? screen->columns : screen->column + a;
    } else {
        fault(screen, "an unknown sequence");
    }
}

static size_t character_size(unsigned char first)
{
    return first < 0x80 ? 1 : first < 0xC0 ? 0 : first < 0xE0 ? 2 : first < 0xF0 ? 3 : 4;
}

void screen_write(struct screen *screen, const char *bytes, size_t size)
{
    screen->bytes += size;
    for (size_t i = 0; i < size; ++i) {
        unsigned char byte = (unsigned char)bytes[i];

        /* ESC ends whatever was not complete. */
        if (byte == '\033')
            screen->sequence_size = 0;
        if (screen->sequence_size == sizeof screen->sequence) {
            fault(screen, "a sequence that is too long");
            screen->sequence_size = 0;
        }
        screen->sequence[screen->sequence_size++] = (char)byte;

        if (screen->sequence[0] == '\033') {
            if (screen->sequence_size == 2 && byte != '[')
                fault(screen, "an unknown sequence");
            else if (screen->sequence_size < 3 || byte < '@' || byte > '~')
                continue;
            else
                finish_sequence(screen);
        } else if (byte < ' ' || byte == 0x7F || character_size((unsigned char)screen->sequence[0]) == 0) {
            fault(screen, "a control character");
        } else if (screen->sequence_size < character_size((unsigned char)screen->sequence[0])) {
            continue;
        } else {
            put(screen);
        }
        screen->sequence_size = 0;
    }
}
