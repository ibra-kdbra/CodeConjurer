/* Turns pictures into control sequences and writes only what has changed. */
#ifndef TETRIS_SCREEN_H
#define TETRIS_SCREEN_H

#include "picture.h"

#include <stddef.h>

typedef struct {
    bool colours;
    bool known;     /* `shown` is what the terminal shows */
    int left, top;  /* where the picture begins */
    Picture shown;
} Screen;

enum { SCREEN_TEXT = 64 * 1024 };

/* Forgets what the terminal shows: the next update clears it and draws everything. */
void screen_forget(Screen *screen);

/* Writes the sequences for a terminal of `columns` x `rows` into `text`, returns their length. */
size_t screen_update(Screen *screen, const Picture *picture, int columns, int rows, char text[SCREEN_TEXT]);

#endif
