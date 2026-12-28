/*
 * language_panel: the box the World menu's language row opens: the languages
 * the game is in, one row each, the one in use marked. Only the drawing and
 * its buttons; the window holds the choice and answers (window_main.c).
 */
#ifndef VEREDAS_LANGUAGE_PANEL_H
#define VEREDAS_LANGUAGE_PANEL_H

#include "canvas.h"
#include "lang.h" /* the languages */
#include "ui.h"

typedef struct {
    int current; /* the language in use, a LANGUAGE_ value */
    int focus;   /* the row Enter chooses */
} LanguagePanelState;

/* Draws the box in the middle of the area and records its buttons: one for
 * each language (UI_KEY_LANGUAGE_FIRST + its value) and close. Too small an
 * area for it: nothing, and the keys still work. */
void language_panel_draw(Ui *u, Canvas *c, int area_x, int area_y, int area_w,
                         int area_h, const LanguagePanelState *st);

#endif
