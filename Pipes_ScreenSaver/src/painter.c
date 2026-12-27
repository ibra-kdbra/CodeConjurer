#include "painter.h"

#include <stdlib.h>
#include <string.h>

bool painter_clear(struct painter *painter, int columns, int rows, struct text *text)
{
    if (painter->shown.cells != NULL && painter->shown.columns == columns
        && painter->shown.rows == rows) {
        picture_clear(&painter->shown);
    } else {
        size_t places = (size_t)columns * (size_t)rows;
        uint64_t *changes = calloc(places, sizeof *changes);
        uint64_t *sorted = calloc(places, sizeof *sorted);
        if (changes == NULL || sorted == NULL || !picture_resize(&painter->shown, columns, rows)) {
            free(changes);
            free(sorted);
            return false;
        }
        free(painter->changes);
        free(painter->sorted);
        painter->changes = changes;
        painter->sorted = sorted;
    }

    text_string(text, painter->bold ? "\033[0;1m\033[2J" : "\033[0m\033[2J");
    painter->pen = 0;
    painter->column = painter->row = -1;
    return true;
}

/* A change is one number: the ink in the upper half, the place in the lower. */
static ink change_ink(uint64_t change)
{
    return (ink)(change >> 32);
}

static size_t find_changes(struct painter *painter, const struct picture *picture)
{
    size_t count = 0;
    size_t columns = (size_t)picture->columns;

    for (int row = 0; row < picture->rows; ++row) {
        const struct cell *wanted = picture_at(picture, 0, row);
        struct cell *shown = picture_at(&painter->shown, 0, row);
        if (memcmp(wanted, shown, columns * sizeof *wanted) == 0)
            continue;
        for (size_t column = 0; column < columns; ++column) {
            if (wanted[column].glyph == shown[column].glyph && wanted[column].ink == shown[column].ink)
                continue;
            size_t place = (size_t)row * columns + column;
            painter->changes[count++] = (uint64_t)wanted[column].ink << 32 | place;
            shown[column] = wanted[column];
        }
    }
    return count;
}

/*
 * Changing the ink costs more bytes than moving the cursor, so all places of one
 * ink are written together. This sorts by the four bytes of the ink, lowest
 * first. Each round keeps the order of equal entries, therefore the places of
 * one ink stay in reading order.
 */
static void sort_by_ink(struct painter *painter, size_t count)
{
    for (int shift = 32; shift < 64; shift += 8) {
        size_t start[257] = { 0 };

        for (size_t i = 0; i < count; ++i)
            ++start[(painter->changes[i] >> shift & 255) + 1];
        if (start[(painter->changes[0] >> shift & 255) + 1] == count)
            continue; /* the same byte everywhere */
        for (int i = 0; i < 256; ++i)
            start[i + 1] += start[i];
        for (size_t i = 0; i < count; ++i) {
            uint64_t change = painter->changes[i];
            painter->sorted[start[change >> shift & 255]++] = change;
        }
        uint64_t *swap = painter->changes;
        painter->changes = painter->sorted;
        painter->sorted = swap;
    }
}

static void move_to(struct painter *painter, int column, int row, struct text *text)
{
    if (painter->row == row && painter->column == column)
        return;
    text_string(text, "\033[");
    if (painter->row == row && painter->column >= 0 && painter->column < column) {
        if (column - painter->column > 1)
            text_number(text, (unsigned)(column - painter->column));
        text_string(text, "C");
    } else {
        text_number(text, (unsigned)row + 1);
        text_string(text, ";");
        text_number(text, (unsigned)column + 1);
        text_string(text, "H");
    }
}

void painter_paint(struct painter *painter, const struct picture *picture, struct text *text)
{
    size_t count = find_changes(painter, picture);
    if (count == 0)
        return;
    sort_by_ink(painter, count);

    /* Between these two marks a terminal that knows them keeps the old picture
     * on the screen, so nobody sees half of the new one. Others ignore them. */
    text_string(text, "\033[?2026h");
    for (size_t i = 0; i < count; ++i) {
        size_t place = (size_t)(painter->changes[i] & UINT32_MAX);
        int row = (int)(place / (size_t)picture->columns);
        int column = (int)(place % (size_t)picture->columns);
        const struct cell *cell = &painter->shown.cells[place];
        ink wanted = change_ink(painter->changes[i]);

        move_to(painter, column, row, text);
        /* An empty place looks the same in every ink. */
        if (cell->glyph != 0 && wanted != painter->pen) {
            ink_select(wanted, text);
            painter->pen = wanted;
        }
        text_add(text, painter->glyphs[cell->glyph].bytes, painter->glyphs[cell->glyph].size);

        /* After the last column terminals differ in where the cursor is. */
        painter->row = row;
        painter->column = column + 1 < picture->columns ? column + 1 : -1;
    }
    text_string(text, "\033[?2026l");
}

void painter_free(struct painter *painter)
{
    picture_free(&painter->shown);
    free(painter->changes);
    free(painter->sorted);
    painter->changes = painter->sorted = NULL;
}
