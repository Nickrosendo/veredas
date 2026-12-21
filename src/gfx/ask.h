/*
 * ask: the question before the world being watched ends: for a new one (r),
 * the latest save (d) or a world code (o), or because the player quits. A box in the middle of the window with a button for every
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
    const char *line;  /* what is lost, or why a save failed; cut to fit */
    const char *go;     /* the button that goes on, naming Enter */
    const char *go_tip; /* its hover label */
    const char *save;   /* the button that saves first, naming s */
    bool can_save;      /* false: no such button (a browser page has no disk) */
} AskBox;

/* Draws the box over the whole canvas's middle, after everything else. Its
 * buttons press '\r' (go on), 's' (save first) and KEY_ESCAPE (keep), side by
 * side, or one under the other in a narrow window. In a very low one the line
 * goes, then the save button (its key still works). */
void ask_draw(Ui *u, Canvas *c, const AskBox *box);

#endif
