/*
 * bars: the bar of buttons along the bottom of the window, and the small
 * world menu above its right end. Each button presses a key the window already
 * answers to; the state structs say what to draw, so the bars are tested
 * without a window.
 */
#ifndef VEREDAS_BARS_H
#define VEREDAS_BARS_H

#include <stdbool.h>
#include <stddef.h> /* size_t */
#include <stdint.h>

#include "canvas.h"
#include "ui.h"

typedef struct {
    bool paused, sandbox, split, demo, following, look_on;
    /* Whether a level key would go anywhere: a level above, a level below. */
    bool level_up, level_down;
    int speed;            /* ticks a second, for the "2/s" label */
    bool has_sound;       /* a build that has any: the sound button is there */
    bool silent;          /* all of it muted: the button's speaker crossed out */
    bool sound_open;      /* its box is open: the button drawn pressed */
    bool world_menu_open; /* the world button drawn pressed */
    bool menu_open;       /* a Sandbox menu or skip open: the bar dim, every
                           * button but sound pressing UI_KEY_MENU_FIRST */
} BottomState;

/* The bar, UI_BAR_H tall, from (0, y) across w pixels. Too narrow for every
 * word, the words go (the tips stay); still too narrow, the least needed
 * buttons go, their keys still working. */
void bar_bottom_draw(Ui *u, Canvas *c, int y, int w, const BottomState *st);

/* The world menu, opened by UI_KEY_WORLD_MENU: its right edge at right_x and
 * its bottom at bottom_y. Rows: new world 'r', copy code 'c', open code 'o',
 * Continue 'd', favourites 'i', sound 'p' (has_sound: a build that has any),
 * language UI_KEY_LANGUAGE, save 's', quit 'q'. A page has no file
 * controls or quit.
 * Replay hides Continue. Availability only changes its appearance and tip. */
void bar_world_menu_draw(Ui *u, Canvas *c, int right_x, int bottom_y, bool page,
                         bool replay, bool save_available, bool has_sound);

/* The same Continue action, centred in the ancestors screen. */
void bar_continue_draw(Ui *u, Canvas *c, int x, int y, int w,
                       bool save_available);

typedef struct {
    bool sandbox, paused, split, game_over;
    char branch;              /* 'A' or 'B' while split */
    int64_t year;
    int season;               /* a SEASON_ value (years.h) */
    int animals, speed;
    /* The ticks a second the world really runs when it cannot keep up with
     * speed, for "120/s (only 64)"; 0 when it keeps up. */
    int real_speed;
    int weather_kind;         /* a WEATHER_ value; WEATHER_NONE for no box */
    float weather_left;       /* 1 at the event's start, 0 at its end */
    char weather_label[80];   /* "drought, ends in summer" */
    char following[24];       /* the followed animal's name, "" when nobody */
    bool by_camera;           /* the camera picked it, not the player */
    char level[32];           /* the level shown, "" on the surface (levels.h) */
    char fps[24];             /* the frames-a-second counter (--fps), "" when off */
    char notice[400];         /* the message of the moment, "" for none */
} TopState;

/* Who is on screen and whose choice that is: "following X" for the player's,
 * "camera on X" for one the camera picked itself, which it may leave. */
void bar_follow_text(const char *name, bool by_camera, char *out, size_t size);

/* The top line, UI_BAR_H tall across w pixels, as boxes: mode, year and
 * season, animals, speed (or paused, or game over), the level when not the
 * surface, the branch while split,
 * the weather while an event holds, the notice in the room left, and who is
 * followed at the right end, with the frames-a-second counter left of that
 * while it is on. Nothing in it is a button. */
void bar_top_draw(Ui *u, Canvas *c, int w, const TopState *st);
/* "1,234,567 animals"; "1 animal" for one. */
void bar_animals_text(int animals, char *out, size_t size);

#endif
