#include "sound_panel.h"

#include <stdio.h> /* snprintf */

#include "palette.h"
#include "text.h"

#define PAD 10
#define NAME_W 64 /* "Effects", and air after it */
#define STEP_W 24 /* the - and + buttons */
#define BAR_CELL 12 /* one step of the volume, its gap included */
#define BAR_CELL_NARROW 6 /* the same in a small window */
#define ROW_H (UI_BUTTON_H + 8)
#define TITLE_H (TEXT_H + 10)
#define WORD_W 44 /* "100 %" or "muted" after the bar */

static uint32_t px_of(Colour k)
{
    return canvas_rgb(k.r, k.g, k.b);
}

/* The mute button's width: that of its longer word, so it stays the same
 * size, under the mouse, when a click changes what it says. */
static int mute_width(void)
{
    UiButton b = {-1, "unmute", NULL, UI_NONE, false, false, false};
    return ui_button_width(&b);
}

/* One volume: its name, less, a bar of steps (cell pixels each), more, the
 * number, and its mute. */
static void draw_row(Ui *u, Canvas *c, int x, int y, int cell, int row,
                     const SoundPanelState *st)
{
    static const char *const NAMES[SOUND_ROWS] = {"Music", "Effects"};
    static const char *const LESS[SOUND_ROWS] = {"music quieter (left)",
                                                 "effects quieter (left)"};
    static const char *const MORE[SOUND_ROWS] = {"music louder (right)",
                                                 "effects louder (right)"};
    static const char *const MUTE[SOUND_ROWS] = {"mute the music (Enter)",
                                                 "mute the effects (Enter)"};
    static const char *const UNMUTE[SOUND_ROWS] = {"unmute the music (Enter)",
                                                   "unmute the effects (Enter)"};
    bool chosen = row == st->focus, muted = st->row_muted[row];
    int volume = st->volume[row];
    int text_y = y + (UI_BUTTON_H - TEXT_H) / 2;
    text_draw(c, x, text_y, NAMES[row],
              px_of(chosen ? PALETTE_BUTTON_TEXT : PALETTE_TEXT_DIM));
    if (chosen) { /* a line under the row the arrow keys change */
        canvas_rect(c, x, y + UI_BUTTON_H, text_width(NAMES[row]), 1,
                    px_of(PALETTE_BUTTON_EDGE));
    }
    x += NAME_W;
    UiButton less = {-1, "-", LESS[row], UI_KEY_SOUND_LESS_FIRST + row, volume == 0,
                     false, false};
    ui_button_sized(u, c, x, y, STEP_W, &less);
    x += STEP_W + 6;
    for (int i = 0; i < st->most; i++) {
        bool on = i < volume;
        Colour k = !on ? PALETTE_BUTTON_FILL : muted ? PALETTE_TEXT_DIM : PALETTE_BUTTON_EDGE;
        canvas_rect(c, x + i * cell, y + 4, cell - 3, UI_BUTTON_H - 8, px_of(k));
    }
    x += st->most * cell + 3;
    UiButton more = {-1, "+", MORE[row], UI_KEY_SOUND_MORE_FIRST + row,
                     volume == st->most, false, false};
    ui_button_sized(u, c, x, y, STEP_W, &more);
    x += STEP_W + 8;
    /* Muted, the bar still shows the volume it will come back at. */
    char number[16] = "muted";
    if (!muted) {
        snprintf(number, sizeof(number), "%d %%",
                 st->most > 0 ? volume * 100 / st->most : 0);
    }
    text_draw(c, x, text_y, number, px_of(muted ? PALETTE_TEXT_DIM : PALETTE_TEXT));
    UiButton mute = {-1, muted ? "unmute" : "mute", muted ? UNMUTE[row] : MUTE[row],
                     UI_KEY_SOUND_MUTE_FIRST + row, false, muted, false};
    ui_button_sized(u, c, x + WORD_W, y, mute_width(), &mute);
}

void sound_panel_draw(Ui *u, Canvas *c, int area_x, int area_y, int area_w,
                      int area_h, const SoundPanelState *st)
{
    int around = 2 * PAD + NAME_W + 2 * STEP_W + 9 + 8 + WORD_W + mute_width();
    int cell = around + st->most * BAR_CELL <= area_w ? BAR_CELL : BAR_CELL_NARROW;
    int w = around + st->most * cell;
    int h = 2 * PAD + TITLE_H + SOUND_ROWS * ROW_H + UI_BUTTON_H +
            (st->device ? 0 : TEXT_H + 6);
    if (w > area_w || h > area_h) {
        return;
    }
    int x = area_x + (area_w - w) / 2, y = area_y + (area_h - h) / 2;
    ui_add_hit(u, x, y, w, h, UI_KEY_BLOCK);
    ui_box(c, x, y, w, h, px_of(PALETTE_TEXT_BACKGROUND), px_of(PALETTE_BUTTON_EDGE));
    text_draw(c, x + PAD, y + PAD, "Sound", px_of(PALETTE_BUTTON_TEXT));
    ui_close_button_key(u, c, x, y, w, UI_KEY_SOUND_CLOSE, "close (p or Esc)");
    int at = y + PAD + TITLE_H;
    for (int row = 0; row < SOUND_ROWS; row++) {
        draw_row(u, c, x + PAD, at, cell, row, st);
        at += ROW_H;
    }
    UiButton all = {-1, st->muted ? "all sound on (b)" : "all sound off (b)",
                    st->muted ? "turn the sound on (b)" : "turn all sound off (b)",
                    UI_KEY_MUTE, false, st->muted, false};
    ui_button(u, c, x + PAD, at, &all);
    if (!st->device) {
        text_draw(c, x + PAD, at + UI_BUTTON_H + 6, "No sound device was found.",
                  px_of(PALETTE_TEXT));
    }
}
