/*
 * What a player shows. A scene calculates pictures one after another. It knows
 * nothing about terminals, time and keys, except for keys of its own.
 */
#ifndef SCENE_H
#define SCENE_H

#include "picture.h"

enum scene_change {
    SCENE_CONTINUES, /* the current picture is the same moment in the new size */
    SCENE_RESTARTS,  /* there is no picture until the next step */
    SCENE_NO_MEMORY
};

struct scene {
    void *self;
    /* Called with the first size before the first step, and after each change. */
    enum scene_change (*resize)(void *self, int columns, int rows);
    /* Calculates the next picture. False if memory runs out. */
    bool (*step)(void *self);
    /* The current picture, in the size of the last resize(). */
    const struct picture *(*picture)(void *self);
    /* May be NULL: a key that the player does not use. True: the scene starts
     * again, and its first picture is wanted now. */
    bool (*key)(void *self, int key);
    /* May be NULL: how many milliseconds the current picture should stay, if that
     * is longer than usual. */
    unsigned (*stay)(void *self);
};

#endif
