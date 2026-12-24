/*
 * sound_panel: the box the p key opens: the music's volume, the animals' and
 * the wind's, a mute for each, and all sound on or off. Only the drawing and its buttons; the
 * window holds the volumes and answers (window_main.c).
 */
#ifndef VEREDAS_SOUND_PANEL_H
#define VEREDAS_SOUND_PANEL_H

#include <stdbool.h>

#include "canvas.h"
#include "ui.h"

/* The two rows, in order: what the up and down arrows move between. */
enum { SOUND_ROW_MUSIC, SOUND_ROW_EFFECTS, SOUND_ROWS };

typedef struct {
    int volume[SOUND_ROWS]; /* 0 to most */
    int most;
    int focus;     /* the row the left and right arrows change */
    bool row_muted[SOUND_ROWS]; /* it cannot be heard: its button says unmute */
    bool muted;    /* neither can */
    bool device;   /* false: the computer has no sound device to play on */
} SoundPanelState;

/* Draws the box in the middle of the area and records its buttons: a less, a
 * more and a mute for each row, all on or off (the b key) and close. Too small an area for
 * it: nothing, and the keys still work. */
void sound_panel_draw(Ui *u, Canvas *c, int area_x, int area_y, int area_w,
                      int area_h, const SoundPanelState *st);

#endif
