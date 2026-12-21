/*
 * ask: the question r opens before a new world takes the place of the one
 * being watched. A box in the middle of the window with a button for every
 * answer, each naming its key. While it is up nothing behind it can be
 * clicked: a press anywhere outside the box keeps the world.
 *
 * Only the drawing and its buttons; the window (window_main.c) opens it,
 * holds the world still meanwhile and answers the keys.
 */
#ifndef VEREDAS_ASK_H
#define VEREDAS_ASK_H

#include <stdbool.h>

#include "canvas.h"
#include "ui.h"

typedef struct {
    const char *title; /* the question */
    const char *line;  /* what is lost, or how a save went; cut to fit */
    bool can_save;     /* false in a browser page, which has no disk */
} AskBox;

/* Draws the box over the whole canvas's middle, after everything else. Its
 * buttons press '\r' (start), 's' (save first) and KEY_ESCAPE (keep), side by
 * side, or one under the other in a narrow window. In a very low one the line
 * goes, then the save button (its key still works). */
void ask_draw(Ui *u, Canvas *c, const AskBox *box);

#endif
